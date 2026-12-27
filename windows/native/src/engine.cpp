#include "engine.h"
#include "conversion_core.h"
#include "editor.h"
#include "input_rules.h"
#include "diagnostics.h"
#include "settings.h"
#include <algorithm>
#include <map>
#include <optional>
#include <utility>

namespace ruswitcher {
namespace {
constexpr ULONG_PTR marker=0x52555357;
constexpr UINT_PTR boundaryTimer=23;
constexpr UINT_PTR expiryTimer=24;
bool down(int key) { return (GetAsyncKeyState(key)&0x8000)!=0; }
bool modified() { return down(VK_CONTROL)||down(VK_MENU)||down(VK_LWIN)||down(VK_RWIN); }
bool useful(HWND window) {
    DWORD process{};
    if (!window || !GetWindowThreadProcessId(window,&process) || process==GetCurrentProcessId())
        return false;
    wchar_t cls[80]{};
    GetClassNameW(window,cls,80);
    return View(cls)!=L"Shell_TrayWnd" && View(cls)!=L"Shell_SecondaryTrayWnd" &&
           View(cls)!=L"Progman" && View(cls)!=L"WorkerW" && View(cls)!=L"#32768";
}
Text application(HWND window) {
    DWORD pid{};
    GetWindowThreadProcessId(window,&pid);
    HANDLE handle=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!handle) return {};
    wchar_t path[1024]{};
    DWORD length=1024;
    const bool ok=QueryFullProcessImageNameW(handle,0,path,&length)!=FALSE;
    CloseHandle(handle);
    if (!ok) return {};
    const auto* slash=wcsrchr(path,L'\\');
    return slash ? slash+1 : path;
}
void switch_layout(const InputTarget& t,HKL layout) {
    if (layout && still_focused(t) && GetKeyboardLayout(t.thread)!=layout)
        PostMessageW(t.foreground,WM_INPUTLANGCHANGEREQUEST,0,reinterpret_cast<LPARAM>(layout));
}
struct Undo {
    InputTarget owner{};
    Text displayed,original;
    HKL current{}, previous{};
    ULONGLONG until{};
    size_t caret{Text::npos};
    bool automatic{};
    FieldId field;
};
}

struct Engine::Impl {
    HWND window{};
    Settings& settings;
    HHOOK keyboard{},mouse{};
    HWINEVENTHOOK foreground{},focus{};
    HWND last{};
    HKL first{},second{};
    bool enabled{};
    UINT_PTR generation{1};
    UINT_PTR focusEvents{};
    HWND editingWindow{};
    DoubleTap tap;
    InputTarget pending{},typing{};
    HKL pendingLayout{},typingLayout{};
    Action pendingAction{};
    bool queued{},busy{};
    ULONGLONG deadline{};
    Undo undo;
    Text suggestion;
    InputTarget caseOwner{};
    Text caseText;
    unsigned caseStep{};
    std::map<Text,HKL> remembered;
    std::optional<Mapping> lastMapping;
    static Impl* instance;

    Impl(HWND owner,Settings& prefs) : window(owner),settings(prefs) {}
    void clear_case() {
        caseOwner={};
        caseText={};
        caseStep=0;
    }
    static void CALLBACK expire(HWND hwnd,UINT,UINT_PTR id,DWORD) {
        KillTimer(hwnd,id);
        if (instance) {
            instance->undo={};
            instance->clear_case();
        }
    }
    void invalidate(bool keep_case=false) {
        ++generation;
        queued=false;
        KillTimer(window,boundaryTimer);
        undo={};
        if (!keep_case) {
            clear_case();
            KillTimer(window,expiryTimer);
        }
        typing={};
        tap.reset();
    }
    void queue(Action action,const InputTarget& t,bool deferred=false) {
        pending=t;
        pendingLayout=GetKeyboardLayout(t.thread);
        pendingAction=action;
        queued=true;
        // A low-level key-up notification precedes the asynchronous key-state update.
        // Wait for the editor to see the release; never synthesize modifier releases.
        deadline=GetTickCount64()+200;
        if (!SetTimer(window,boundaryTimer,deferred?25:10,timer)) queued=false;
    }
    static void CALLBACK timer(HWND hwnd,UINT,UINT_PTR id,DWORD) {
        KillTimer(hwnd,id);
        if (instance && instance->queued)
            PostMessageW(hwnd,kTriggerMessage,instance->generation,0);
    }
    bool is_trigger(DWORD vk) const {
        const auto trigger=settings.options.trigger;
        return trigger==VK_CONTROL ? control(vk) : vk==trigger;
    }
    void key(DWORD vk,bool up,DWORD time) {
        if (!enabled) return;
        if (is_trigger(vk)) {
            if (!up) {
                tap.press(vk,time,down(VK_MENU) || down(VK_SHIFT) || down(VK_LWIN) || down(VK_RWIN));
                return;
            }
            InputTarget t;
            capture_input_target(t);
            if (tap.release(vk,time,t)) {
                ++generation;
                queue(Action::Convert,t);
            }
            return;
        }
        if (up) {
            if (vk==VK_SPACE && queued && pendingAction==Action::Space) {
                KillTimer(window,boundaryTimer);
                PostMessageW(window,kTriggerMessage,generation,0);
            }
            return;
        }
        const auto& opt=settings.options;
        InputTarget t;
        const bool can_type=!modified() && capture_input_target(t);
        const bool continuing=can_type && same_input_target(t,typing) && typingLayout==GetKeyboardLayout(t.thread);
        const auto effect=key_effect(vk,can_type,continuing,opt);
        invalidate(opt.hotkeys && (vk==VK_F7 || vk==VK_LSHIFT || vk==VK_RSHIFT || control(vk)));
        if (effect==KeyEffect::Space) queue(Action::Space,t,true);
        else if (effect==KeyEffect::Word) {
            typing=t;
            typingLayout=GetKeyboardLayout(t.thread);
        }
    }
    static LRESULT CALLBACK keyboard_cb(int code,WPARAM msg,LPARAM data) {
        if (instance && code==HC_ACTION) {
            const auto* k=reinterpret_cast<KBDLLHOOKSTRUCT*>(data);
            if (k->dwExtraInfo!=marker)
                instance->key(k->vkCode,msg==WM_KEYUP || msg==WM_SYSKEYUP,k->time);
        }
        return CallNextHookEx(nullptr,code,msg,data);
    }
    static LRESULT CALLBACK mouse_cb(int code,WPARAM msg,LPARAM data) {
        if (instance && code==HC_ACTION && (msg==WM_LBUTTONDOWN || msg==WM_RBUTTONDOWN ||
                                          msg==WM_MBUTTONDOWN)) instance->invalidate();
        return CallNextHookEx(nullptr,code,msg,data);
    }
    static void CALLBACK event_cb(HWINEVENTHOOK,DWORD event,HWND hwnd,LONG,LONG,DWORD,DWORD) {
        auto* p=instance;
        if (!p || !hwnd) return;
        if (event==EVENT_SYSTEM_FOREGROUND) {
            if (hwnd!=GetForegroundWindow()) return;
            if (hwnd==p->editingWindow) ++p->focusEvents;
            p->invalidate();
            if (!useful(hwnd)) return;
            p->last=hwnd;
            if (p->enabled && p->settings.options.remember) {
                const auto name=application(hwnd);
                InputTarget t;
                if (!name.empty() && capture_input_target(t) && t.foreground==hwnd) {
                    auto found=p->remembered.find(name);
                    if (found!=p->remembered.end()) switch_layout(t,found->second);
                }
            }
        } else if (GetAncestor(hwnd,GA_ROOT)==GetForegroundWindow()) {
            if (GetForegroundWindow()==p->editingWindow) ++p->focusEvents;
            p->invalidate();
        }
    }
    bool install() {
        instance=this;
        if (useful(GetForegroundWindow())) last=GetForegroundWindow();
        const auto mod=GetModuleHandleW(nullptr);
        keyboard=SetWindowsHookExW(WH_KEYBOARD_LL,keyboard_cb,mod,0);
        mouse=SetWindowsHookExW(WH_MOUSE_LL,mouse_cb,mod,0);
        const auto flags=WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS;
        foreground=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,event_cb,0,0,flags);
        focus=SetWinEventHook(EVENT_OBJECT_FOCUS,EVENT_OBJECT_FOCUS,nullptr,event_cb,0,0,flags);
        return keyboard && mouse && foreground && focus;
    }
    ~Impl() {
        KillTimer(window,boundaryTimer);
        KillTimer(window,expiryTimer);
        if (keyboard) UnhookWindowsHookEx(keyboard);
        if (mouse) UnhookWindowsHookEx(mouse);
        if (focus) UnhookWinEvent(focus);
        if (foreground) UnhookWinEvent(foreground);
        if (instance==this) instance=nullptr;
    }

    void execute(Action action,const InputTarget& t,HKL source) {
        if (!enabled || busy || modified() || down(VK_SHIFT) || !still_focused(t)) {
            log_event(L"cancel: modifiers or focus");
            return;
        }
        const auto stamp=generation;
        const auto initialFocus=focusEvents;
        busy=true;
        editingWindow=t.foreground;
        struct Guard {
            Impl& engine;
            ~Guard(){engine.busy=false;engine.editingWindow=nullptr;}
        } guard{*this};
        const auto current=[&] {
            InputTarget actual;
            return !modified() && !down(VK_SHIFT) && still_focused(t) &&
                inspect_input_target(actual)==InputSafety::Editable && same_input_target(t,actual) &&
                source==GetKeyboardLayout(t.thread) && enabled && generation==stamp;
        };
        HKL other=paired_target_layout(source,first,second);
        const bool can_word=same_input_target(typing,t) && typingLayout==source;
        auto previous=std::exchange(undo,Undo{});
        if (action!=Action::Case) clear_case();
        typing={};
        if (!current()) { log_event(L"cancel: editor unavailable"); return; }
        if (action==Action::First || action==Action::Second || action==Action::Switch) {
            const auto dest=action==Action::First ? first : action==Action::Second ? second : other;
            switch_layout(t,dest);
            if (settings.options.remember && dest) remembered[application(t.foreground)]=dest;
            return;
        }
        const bool reverting=action==Action::Convert && !previous.displayed.empty();
        if (reverting && (!same_input_target(t,previous.owner) || source!=previous.current ||
                          GetTickCount64()>previous.until)) return;
        if (!other && action!=Action::Case && !reverting) { log_event(L"cancel: pair"); return; }
        const Options opt=settings.options;
        if (action==Action::Space) {
            const auto name=application(t.foreground);
            if (name.empty() || listed(opt.apps,name)) return;
        }
        Editor editor;
        Request req=reverting ? Request::Undo : action==Action::Space ? Request::AfterSpace :
                    action==Action::Line ? Request::Line :
                    action==Action::Convert ? (can_word ? Request::Word : Request::Selection) :
                    Request::WordOrSelection;
        if (!editor.open(t,req,previous.displayed) ||
            (reverting && (previous.caret!=editor.caret() || previous.field!=editor.field())) ||
            !current()) { log_event(L"cancel: range"); return; }
        const Text& original=editor.text;
        if (action==Action::Exclude) {
            settings.exclude_word(original);
            return;
        }
        Decision result;
        if (reverting) result={previous.original,previous.previous};
        else if (action==Action::Case) {
            if (!same_input_target(caseOwner,t) || original!=caseText) clear_case();
            result={cycle_case(original,editor.selected,caseStep),source};
        }
        else {
            if (!lastMapping || lastMapping->source!=source || lastMapping->target!=other)
                lastMapping.emplace(source,other);
            const auto& mapping=*lastMapping;
            // Cancel expensive dictionary work when typing resumes. A partial
            // decision must never be applied, including a partial typo search.
            const auto until=GetTickCount64()+(action==Action::Space ? 180 : 500);
            bool cancelled=false;
            const auto valid=[&](HKL layout,const Text& word) {
                if (cancelled || generation!=stamp || GetTickCount64()>=until) {
                    cancelled=true;
                    return false;
                }
                return system_word(layout,word);
            };
            if (action==Action::Space) {
                result=mapping.automatic(View(original).substr(0,original.size()-1),opt,valid);
                if (result.text.empty()) return;
                result.text+=L' ';
            } else if (editor.selected || action==Action::Line) {
                result=mapping.selection(original,opt.mode,valid);
            } else {
                if (original.size()>128) return;
                result={mapping.manual(original,valid),other};
            }
            if (cancelled || generation!=stamp || GetTickCount64()>=until) {
                log_event(L"cancel: stale dictionary decision");
                return;
            }
        }
        if (!result.layout || !editor.replace(result.text,current)) {
            log_event(result.text==original ? L"unchanged" : L"cancel: replace");
            return;
        }
        log_event(L"replacement dispatched");
        const auto& owner=editor.target();
        if (!can_record_change(generation-stamp,focusEvents-initialFocus,editor.confirmed_value()) ||
            !enabled || !still_focused(owner) || source!=GetKeyboardLayout(owner.thread)) return;
        if (action==Action::Case) {
            if (editor.selected || !SetTimer(window,expiryTimer,60000,expire)) clear_case();
            else { caseOwner=owner; caseText=std::move(result.text); }
            return;
        }
        switch_layout(owner,result.layout);
        if (opt.remember) remembered[application(t.foreground)]=result.layout;
        const auto caret=editor.caret_after(result.text);
        if (reverting && previous.automatic && opt.suggest && result.text.ends_with(L' ') &&
            result.text.size()>1 && result.text.size()<=65) {
            suggestion=result.text.substr(0,result.text.size()-1);
            SendMessageW(window,kSuggestExclusion,0,0);
        }
        if (SetTimer(window,expiryTimer,60000,expire))
            undo={owner,std::move(result.text),original,result.layout,source,GetTickCount64()+60000,
                  caret,action==Action::Space,editor.field()};
    }
};
Engine::Impl* Engine::Impl::instance{};
Engine::Engine(HWND window,Settings& prefs) noexcept : impl_(new Impl(window,prefs)) {}
Engine::~Engine() {delete impl_;}
bool Engine::install() noexcept {return impl_->install();}
void Engine::dispatch(UINT_PTR stamp) noexcept {
    if (!impl_->queued || stamp!=impl_->generation) return;
    if ((modified() || down(VK_SHIFT)) && GetTickCount64()<impl_->deadline) {
        SetTimer(impl_->window,boundaryTimer,10,Impl::timer);
        return;
    }
    impl_->queued=false;
    const auto t=impl_->pending;
    impl_->execute(impl_->pendingAction,t,impl_->pendingLayout);
}
void Engine::run(Action action,bool restore) noexcept {
    const auto expected=impl_->last;
    if (restore && (!useful(expected) ||
        (GetForegroundWindow()!=expected && !SetForegroundWindow(expected)))) return;
    InputTarget t;
    if (!capture_input_target(t) || (restore && t.foreground!=expected)) return;
    impl_->execute(action,t,GetKeyboardLayout(t.thread));
}
void Engine::reset() noexcept {impl_->invalidate();}
bool Engine::has_suggestion() const noexcept {return !impl_->suggestion.empty();}
void Engine::finish_suggestion(bool accept) noexcept {
    if (accept && impl_->settings.options.suggest) impl_->settings.exclude_word(impl_->suggestion);
    impl_->suggestion.clear();
}
void Engine::shortcut(Action action) noexcept {
    InputTarget t;
    if (impl_->enabled && capture_input_target(t)) {
        impl_->invalidate(action==Action::Case);
        impl_->queue(action,t);
        impl_->deadline=GetTickCount64()+900;
    }
}
void Engine::set_enabled(bool value) noexcept {
    impl_->enabled=false;
    finish_suggestion(false);
    reset();
    if (value) prepare_dictionaries(impl_->first,impl_->second,impl_->settings.options);
    impl_->enabled=value;
}
bool Engine::enabled() const noexcept {return impl_->enabled;}
void Engine::set_layout_pair(HKL a,HKL b) noexcept {
    impl_->first=a; impl_->second=b;
    if (impl_->enabled && !impl_->busy) prepare_dictionaries(a,b,impl_->settings.options);
    if (!impl_->busy) impl_->lastMapping.reset();
    impl_->remembered.clear();
    reset();
}
void Engine::remember_foreground() noexcept {
    if (useful(GetForegroundWindow())) impl_->last=GetForegroundWindow();
}
} // namespace ruswitcher
