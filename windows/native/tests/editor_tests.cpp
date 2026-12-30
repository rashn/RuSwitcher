#include "../src/editor.h"
#include "../src/input_rules.h"
#include <iostream>

using namespace ruswitcher;
namespace {
int checks{}, failures{};
HWND active{};
bool focus(const InputTarget& t) noexcept {
    return active && t.focused==active && t.thread==GetCurrentThreadId();
}
void check(bool ok, const char* description) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr<<"FAIL "<<description<<"\n";
    }
}
void exercise(const wchar_t* name, bool rich, bool rtl=false) {
    HWND h=CreateWindowExW(rtl?WS_EX_RTLREADING|WS_EX_RIGHT:0,name,L"",WS_POPUP|ES_MULTILINE|ES_WANTRETURN,
                           0,0,500,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(h!=nullptr,"create hidden editor");
    if (!h) return;
    active=h;
    const InputTarget target{h,h,GetCurrentThreadId()};
    DoubleTap tap;
    auto ctrl=[&](DWORD t) {
        tap.press(VK_LCONTROL,t,false);
        return tap.release(VK_LCONTROL,t+30,target);
    };
    check(!ctrl(10) && ctrl(150) && !ctrl(200),"two taps only once");
    check(!ctrl(750),"slow taps");
    tap.reset();
    tap.press(VK_LCONTROL,800,true);
    check(!tap.release(VK_LCONTROL,830,target) && !ctrl(900),"modifier chord");
    tap.press(VK_RCONTROL,950,false);
    check(!tap.release(VK_RCONTROL,990,target),"different Ctrl sides");
    tap.press(VK_RCONTROL,1000,false);
    check(!tap.release(VK_RCONTROL,1050,{h,h,target.thread+1}),"different thread");
    Options opt;
    check(key_effect(VK_SPACE,true,true,opt)==KeyEffect::Reset,"auto off by default");
    opt.automatic=true;
    check(key_effect(VK_SPACE,true,true,opt)==KeyEffect::Space &&
          key_effect(VK_SPACE,true,false,opt)==KeyEffect::Reset,"one boundary");
    for (auto k:{VK_RETURN,VK_TAB,VK_LEFT,VK_DELETE})
        check(key_effect(k,true,true,opt)==KeyEffect::Reset,"navigation and submission");
    check(key_effect(VK_TAB,false,true,opt)==KeyEffect::Reset &&
          key_effect(VK_BACK,false,true,opt)==KeyEffect::Reset &&
          key_effect(VK_BACK,true,true,opt)==KeyEffect::Word,"modified and normal Backspace");
    auto set=[&](Text s,int a,int b) {
        SetWindowTextW(h,s.c_str());
        SendMessageW(h,EM_SETSEL,a,b);
    };
    auto content=[&]() {
        wchar_t value[512]{};
        GetWindowTextW(h,value,512);
        return Text(value);
    };
    auto current=[&](){return focus(target);};
    auto change=[&](Request req,View expected,const Text& output) {
        Editor e(focus);
        const bool opened=e.open(target,req,expected);
        const bool ok=opened && e.text==expected && e.replace(output,current);
        if (!ok) {
            DWORD a{},b{};
            SendMessageW(h,EM_GETSEL,reinterpret_cast<WPARAM>(&a),reinterpret_cast<LPARAM>(&b));
            std::cerr<<"rich="<<rich<<" open="<<opened<<" span="<<a<<":"<<b
                     <<" size="<<content().size()<<" read="<<e.text.size()<<" expected="<<expected.size()<<"\n";
        }
        return ok;
    };
    set(L"abc ghbdtn end",10,10);
    check(change(manual_request(false),L"ghbdtn",L"привет") && content()==L"abc привет end",
          "manual after navigation without typing history");
    check(change(Request::Undo,L"привет",L"ghbdtn"),"undo after navigation");
    set(L"abc ghbdtn!  end",13,13);
    check(change(manual_request(false),L"ghbdtn!  ",L"привет!  ") && content()==L"abc привет!  end",
          "preserve spaces, punctuation and suffix");
    check(change(Request::Undo,L"привет!  ",L"ghbdtn!  ") && content()==L"abc ghbdtn!  end",
          "undo with spaces");
    set(L"abc ghbdtn",4,10);
    check(change(manual_request(false),L"ghbdtn",L"привет") && content()==L"abc привет",
          "explicit selection still takes priority");
    for (auto s:{L"abc\r\n  ",L"abc\t ",L"abc\x007F",L"   "}) {
        set(s,-1,-1);
        SendMessageW(h,EM_SETSEL,GetWindowTextLengthW(h),GetWindowTextLengthW(h));
        check(!Editor(focus).open(target,manual_request(false)),"do not cross line, tab, DEL or empty field");
    }
    set(L"abc ghbdtn end",10,10);
    check(change(Request::Word,L"ghbdtn",L"привет") && content()==L"abc привет end","word and suffix");
    check(change(Request::Undo,L"привет",L"ghbdtn") && content()==L"abc ghbdtn end","undo word");
    check(change(Request::Line,L"abc ghbdtn",L"тест") && content()==L"тест end","line before caret");
    check(change(Request::Undo,L"тест",L"abc ghbdtn"),"undo line");
    set(L"ghbdtn ",7,7);
    check(change(Request::AfterSpace,L"ghbdtn ",L"привет ") && content()==L"привет ","single space");
    check(change(Request::Undo,L"привет ",L"ghbdtn "),"undo boundary");
    set(L"ghbdtn\r\n😀\tvbh",0,-1);
    Text original=rich?L"ghbdtn\r😀\tvbh":L"ghbdtn\r\n😀\tvbh";
    Text fixed=rich?L"привет\r😀\tмир":L"привет\r\n😀\tмир";
    check(change(Request::Selection,original,fixed),"unicode multiline selection");
    check(change(Request::Undo,fixed,original) && content()==L"ghbdtn\r\n😀\tvbh","unicode multiline undo");
    set(L"ghbdtn אבָ",6,6);
    check(change(Request::Line,L"ghbdtn",L"привет") && content()==L"привет אבָ","RTL suffix");
    check(change(Request::Undo,L"привет",L"ghbdtn") && content()==L"ghbdtn אבָ","RTL suffix undo");
    set(L"אבָ ghbdtn שָׁלוֹם",4,10);
    check(change(Request::Selection,L"ghbdtn",L"привет") && content()==L"אבָ привет שָׁלוֹם","RTL selection");
    check(change(Request::Undo,L"привет",L"ghbdtn") && content()==L"אבָ ghbdtn שָׁלוֹם","RTL selection undo");
    set(L"😀 ghbdtn",1,3);
    Editor half(focus);
    // Some RichEdit versions snap the endpoint to a whole scalar themselves.
    check(!half.open(target,Request::Selection) || half.text==L"😀 " || half.text==L" ","reject half emoji");
    set(L"ghbdtn 😀",0,7);
    Editor invalid(focus);
    check(invalid.open(target,Request::Selection) && !invalid.replace(Text(1,0xD800),current)
          && content()==L"ghbdtn 😀","reject malformed output");
    if (!rich) {
        set(L"abc\r\ndef",0,4);
        Editor line(focus);
        check(!line.open(target,Request::Selection) || line.text!=L"abc\r","reject half CRLF");
    }
    set(L"abc ghbdtn",3,3);
    Editor expired(focus);
    check(expired.open(target,Request::Word),"open before read-only");
    SendMessageW(h,EM_SETREADONLY,TRUE,0);
    check(!expired.replace(L"def",current) && content()==L"abc ghbdtn","readonly during replacement");
    SendMessageW(h,EM_SETREADONLY,FALSE,0);
    set(L"ghbdtn.example",6,-1);
    check(!Editor(focus).open(target,manual_request(true)),"do not replace suggested suffix");
    check(!Editor(focus).open(target,Request::AfterSpace),"selection blocks auto");
    set(L"",0,0);
    check(!Editor(focus).open(target,Request::Word),"empty after deletion");
    set(L"ghbdtn",6,6);
    Editor move(focus);
    check(move.open(target,Request::Word),"open before caret moves");
    SendMessageW(h,EM_SETSEL,3,3);
    check(!move.replace(L"привет",current) && content()==L"ghbdtn","moved caret");
    set(L"ghbdtn",6,6);
    Editor stale(focus);
    check(stale.open(target,Request::Word),"open before text changes");
    set(L"123456",6,6);
    check(!stale.replace(L"привет",current) && content()==L"123456","same length changed text");
    check(!Editor(focus).open(target,Request::Undo,L"ghbdtn"),"wrong undo content");
    Editor cancel(focus);
    int calls{};
    check(cancel.open(target,Request::Word) && !cancel.replace(L"привет",[&](){return ++calls<3;}) &&
          content()==L"123456" && LOWORD(SendMessageW(h,EM_GETSEL,0,0))==6,"cancel restores caret");
    SendMessageW(h,EM_SETLIMITTEXT,6,0);
    Editor limited(focus);
    check(limited.open(target,Request::Word) && !limited.replace(L"1234567",current) &&
          content()==L"123456","maximum length");
    SendMessageW(h,EM_SETLIMITTEXT,4096,0);
    Editor blur(focus);
    check(blur.open(target,Request::Word),"open before focus changes");
    active=nullptr;
    check(!blur.replace(L"привет",[](){return true;}) && content()==L"123456","lost focus");
    active=h;
    SendMessageW(h,EM_SETREADONLY,TRUE,0);
    check(!Editor(focus).open(target,Request::Word),"read only");
    SendMessageW(h,EM_SETREADONLY,FALSE,0);
    EnableWindow(h,FALSE);
    check(!Editor(focus).open(target,Request::Word),"disabled");
    DestroyWindow(h);
    h=CreateWindowExW(0,name,L"",WS_POPUP|ES_PASSWORD,0,0,400,40,nullptr,nullptr,
                      GetModuleHandleW(nullptr),nullptr);
    active=h;
    check(h && inspect_native_edit(h)==InputSafety::Protected,"masked edit");
    check(!Editor(focus).open({h,h,GetCurrentThreadId()},Request::Word),"password rejected");
    DestroyWindow(h);
    active=nullptr;
}
}
int main() {
    check(can_record_change(0,0,false),"normal edit without interruptions");
    check(can_record_change(2,2,true),"verified same-field reactivation");
    check(!can_record_change(2,2,false),"no exception for unverified field");
    check(!can_record_change(3,2,true),"intervening user input");
    check(!can_record_change(1,0,true),"other window activated");
    constexpr View source=L"ghbdtn\nvbh", result=L"привет\nмир";
    check(safe_value_change(source,source,result),"whole multiline edit");
    check(safe_value_change(result,result,source),"whole multiline undo");
    check(safe_value_change(L"😀\tgh\r\n",L"😀\tgh\r\n",L"😀\tпр\r\n"),"tabs emoji CRLF");
    check(!safe_value_change(L"s ghbdtn\nvbh",source,result),"preserve prefix");
    check(!safe_value_change(L"ghbdtn\nvbh!",source,result),"preserve suffix");
    check(!safe_value_change(L"ghbdtn\rvbh",source,result),"different line ending");
    check(!safe_value_change(source,source,L"при\nветмир"),"moved newline");
    check(!safe_value_change(source,source,L"привет\tмир"),"different separator");
    check(!safe_value_change(L"single",L"single",L"one\ntw"),"no control expansion");
    check(!safe_value_change(source,source,L"привет\nмир!"),"length change");
    check(!safe_value_change(source,source,L"привет\nми\xD800"),"malformed output");
    int available=0;
    auto conflict=bind_shortcuts(true,[&](int,int key,bool) {
        if (key==VK_F8 || key==VK_F10) return false;
        ++available;
        return true;
    });
    check(conflict==L"F8, F10" && available==4,"preserve available hotkeys");
    int removed=0;
    check(bind_shortcuts(false,[&](int,int,bool on){if (!on) ++removed; return false;}).empty() &&
          removed==6,"release all hotkeys on pause");
    FieldId id;
    auto* ids=SafeArrayCreateVector(VT_I4,0,3);
    if (!ids) return 1;
    LONG index=2, value=12;
    SafeArrayPutElement(ids,&index,&value);
    check(match_field(ids,id) && match_field(ids,id),"stable UIA field");
    value=13;
    SafeArrayPutElement(ids,&index,&value);
    check(!match_field(ids,id) && id.back()==12,"different field in same window");
    check(!match_field(nullptr,id),"missing runtime id");
    SafeArrayDestroy(ids);
    exercise(L"Edit",false);
    exercise(L"Edit",false,true);
    auto module=LoadLibraryExW(L"Msftedit.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    check(module!=nullptr,"load system Rich Edit");
    if (module) {
        exercise(L"RICHEDIT50W",true);
        exercise(L"RICHEDIT50W",true,true);
        FreeLibrary(module);
    }
    std::cout<<checks<<" editor checks; failures: "<<failures<<"\n";
    return failures?1:0;
}
