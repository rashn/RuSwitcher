#include "tray.h"

#include "engine.h"
#include "input_rules.h"
#include "settings.h"

#include <shellapi.h>

namespace ruswitcher {
namespace {
constexpr UINT kTrayMessage = WM_APP + 2;
constexpr UINT kCommandEnabled = 100;
constexpr UINT kCommandLine = 101;
constexpr UINT kCommandAutostart = 102;
constexpr UINT kCommandAbout = 103;
constexpr UINT kCommandExit = 104;
constexpr UINT kPreferences=105;
constexpr UINT kCase=106;
constexpr UINT kSwitch=107;
constexpr UINT kExclude=108;
constexpr UINT kAcceptSuggestion=109;
constexpr UINT_PTR kSuggestionTimer=25;
constexpr Action shortcuts[]{Action::Case,Action::Line,Action::Switch,Action::First,Action::Second,Action::Exclude};
constexpr DWORD triggers[]{VK_CONTROL,VK_LCONTROL,VK_RCONTROL};
constexpr UINT kFirstLayoutBase = 200;
constexpr UINT kSecondLayoutBase = 300;
constexpr UINT kIconId = 1;

UINT checked(bool value) noexcept { return MF_STRING | (value ? MF_CHECKED : MF_UNCHECKED); }
struct PreferencesContext {
    Settings& settings;
    HWND dialog{};
};

INT_PTR CALLBACK preferences(HWND dialog,UINT msg,WPARAM wp,LPARAM lp) {
    auto* settings=reinterpret_cast<Settings*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (msg==WM_INITDIALOG) {
        auto& context=*reinterpret_cast<PreferencesContext*>(lp);
        context.dialog=dialog;
        SetWindowLongPtrW(dialog,DWLP_USER,reinterpret_cast<LONG_PTR>(&context.settings));
        const auto& opt=context.settings.options;
        CheckDlgButton(dialog,1014,opt.suggest?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(dialog,1015,opt.hide_tray?BST_CHECKED:BST_UNCHECKED);
        int index=0;
        for (auto s:{L"Двойной Ctrl",L"Двойной левый Ctrl",L"Двойной правый Ctrl"})
            SendDlgItemMessageW(dialog,1001,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s));
        for (int i=0;i<3;++i) if (opt.trigger==triggers[i]) index=i;
        SendDlgItemMessageW(dialog,1001,CB_SETCURSEL,index,0);
        for (auto s:{L"Умный · по словам",L"По текущей раскладке",L"По тексту · в обе стороны"})
            SendDlgItemMessageW(dialog,1002,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s));
        SendDlgItemMessageW(dialog,1002,CB_SETCURSEL,static_cast<WPARAM>(opt.mode),0);
        int id=1003;
        for (bool on:{opt.automatic,opt.two_caps,opt.typos,opt.expansions,opt.remember,opt.hotkeys})
            CheckDlgButton(dialog,id++,on?BST_CHECKED:BST_UNCHECKED);
        id=1010;
        for (auto* field:{&opt.deny,&opt.always,&opt.apps,&opt.abbreviations}) {
            SendDlgItemMessageW(dialog,id,EM_SETLIMITTEXT,4095,0);
            SetDlgItemTextW(dialog,id++,field->c_str());
        }
        SetForegroundWindow(dialog);
        return TRUE;
    }
    if (msg!=WM_COMMAND || !settings) return FALSE;
    if (LOWORD(wp)==IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    if (LOWORD(wp)==1016) { EndDialog(dialog,1016); return TRUE; }
    if (LOWORD(wp)!=IDOK) return FALSE;
    auto& opt=settings->options;
    auto trigger=SendDlgItemMessageW(dialog,1001,CB_GETCURSEL,0,0);
    auto mode=SendDlgItemMessageW(dialog,1002,CB_GETCURSEL,0,0);
    if (trigger<0 || trigger>2 || mode<0 || mode>2) return TRUE;
    opt.trigger=triggers[trigger];
    opt.suggest=IsDlgButtonChecked(dialog,1014)==BST_CHECKED;
    opt.hide_tray=IsDlgButtonChecked(dialog,1015)==BST_CHECKED;
    opt.mode=static_cast<Mode>(mode);
    int id=1003;
    for (auto* flag:{&opt.automatic,&opt.two_caps,&opt.typos,&opt.expansions,&opt.remember,&opt.hotkeys})
        *flag=IsDlgButtonChecked(dialog,id++)==BST_CHECKED;
    id=1010;
    for (auto* field:{&opt.deny,&opt.always,&opt.apps,&opt.abbreviations}) {
        wchar_t value[4096]{};
        GetDlgItemTextW(dialog,id++,value,4096);
        *field=value;
    }
    settings->save_options();
    EndDialog(dialog,IDOK);
    return TRUE;
}
}

struct Tray::Impl {
    HWND window{};
    HINSTANCE instance{};
    Engine& engine;
    Settings& settings;
    NOTIFYICONDATAW icon{};
    UINT taskbar_created{};
    bool visible{},dialog_open{};
    PreferencesContext prefs{settings};
    void bind(bool enable) {
        const auto conflicts=bind_shortcuts(enable,[&](int id,int key,bool on) {
            UnregisterHotKey(window,id);
            return !on || RegisterHotKey(window,id,MOD_CONTROL|MOD_SHIFT|MOD_NOREPEAT,key);
        });
        if (!conflicts.empty()) {
            const Text message=L"Не удалось назначить Ctrl + Shift для клавиш: "+conflicts+
                L". Остальные сочетания доступны. Для повторной попытки откройте и сохраните настройки.";
            MessageBoxW(nullptr,message.c_str(),L"RuSwitcher",MB_OK|MB_ICONWARNING);
        }
    }
    void configure() {
        if (dialog_open) {
            const auto dialog=prefs.dialog;
            if (dialog && IsWindow(dialog)) {
                if (IsIconic(dialog)) ShowWindow(dialog,SW_RESTORE);
                SetForegroundWindow(dialog);
            }
            return;
        }
        dialog_open=true;
        const bool active=engine.enabled();
        engine.set_enabled(false);
        bind(false);
        const auto result=DialogBoxParamW(instance,MAKEINTRESOURCEW(110),nullptr,preferences,
                                          reinterpret_cast<LPARAM>(&prefs));
        prefs.dialog=nullptr;
        if (result==1016) {
            PostQuitMessage(0);
            return;
        }
        if (result==-1)
            MessageBoxW(nullptr,L"Не удалось открыть настройки.",L"RuSwitcher",MB_OK|MB_ICONERROR);
        engine.set_enabled(active);
        bind(active && settings.options.hotkeys);
        dialog_open=false;
        if (settings.options.hide_tray && visible) {
            if (Shell_NotifyIconW(NIM_DELETE,&icon)) visible=false;
        } else if (!visible && !settings.options.hide_tray && !add()) {
            MessageBoxW(nullptr,L"Не удалось показать значок. Запустите RuSwitcher ещё раз для настроек.",
                        L"RuSwitcher",MB_OK|MB_ICONWARNING);
        }
        refresh();
    }

    Impl(HWND owner, HINSTANCE module, Engine& input, Settings& preferences) noexcept
        : window(owner), instance(module), engine(input), settings(preferences) {}

    bool add() noexcept {
        if (settings.options.hide_tray) return true;
        icon = {};
        icon.cbSize = sizeof(icon);
        icon.hWnd = window;
        icon.uID = 1;
        icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        icon.uCallbackMessage = kTrayMessage;
        icon.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(kIconId));
        if (!icon.hIcon) icon.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        lstrcpynW(icon.szTip, engine.enabled() ? L"RuSwitcher · Активен" : L"RuSwitcher · Пауза",
                  static_cast<int>(std::size(icon.szTip)));
        visible = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
        if (visible) {
            icon.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &icon);
        }
        return visible;
    }

    void refresh() noexcept {
        if (!visible) return;
        icon.uFlags = NIF_TIP;
        lstrcpynW(icon.szTip, engine.enabled() ? L"RuSwitcher · Активен" : L"RuSwitcher · Пауза",
                  static_cast<int>(std::size(icon.szTip)));
        Shell_NotifyIconW(NIM_MODIFY, &icon);
    }

    void show_menu() noexcept {
        engine.remember_foreground();
        const HMENU menu = CreatePopupMenu();
        const HMENU first = CreatePopupMenu();
        const HMENU second = CreatePopupMenu();
        if (!menu || !first || !second) return;

        AppendMenuW(menu, checked(engine.enabled()), kCommandEnabled, L"Включён");
        AppendMenuW(menu, MF_STRING, kCommandLine, L"Исправить строку до курсора");
        AppendMenuW(menu,MF_STRING,kCase,L"Сменить регистр");
        AppendMenuW(menu,MF_STRING,kSwitch,L"Переключить раскладку");
        AppendMenuW(menu,MF_STRING,kExclude,L"Не исправлять это слово");
        if (engine.has_suggestion())
            AppendMenuW(menu,MF_STRING,kAcceptSuggestion,L"Исключить слово из последней отмены");
        AppendMenuW(menu,MF_STRING,kPreferences,L"Настройки…");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

        const auto& layouts = settings.layouts();
        for (std::size_t index = 0; index < layouts.size() && index < 90; ++index) {
            AppendMenuW(first, checked(layouts[index].handle == settings.first_layout()),
                        kFirstLayoutBase + static_cast<UINT>(index), layouts[index].name.c_str());
            AppendMenuW(second, checked(layouts[index].handle == settings.second_layout()),
                        kSecondLayoutBase + static_cast<UINT>(index), layouts[index].name.c_str());
        }
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(first), L"Первая раскладка");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(second), L"Вторая раскладка");
        AppendMenuW(menu, checked(settings.autostart_enabled()), kCommandAutostart,
                    L"Запускать при входе");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, kCommandAbout, L"О программе");
        AppendMenuW(menu, MF_STRING, kCommandExit, L"Выйти");

        POINT point{};
        GetCursorPos(&point);
        SetForegroundWindow(window);
        TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, point.x, point.y, 0, window,
                       nullptr);
        PostMessageW(window, WM_NULL, 0, 0);
        DestroyMenu(menu);
    }

    void command(UINT id) noexcept {
        if (dialog_open) return;
        if (id==kPreferences) configure();
        else if (id==kAcceptSuggestion) engine.finish_suggestion(true);
        else if (id==kCase) engine.run(Action::Case,true);
        else if (id==kSwitch) engine.run(Action::Switch,true);
        else if (id==kExclude) engine.run(Action::Exclude,true);
        else if (id == kCommandEnabled) {
            const bool value = !engine.enabled();
            engine.set_enabled(value);
            settings.set_enabled(value);
            bind(value && settings.options.hotkeys);
            refresh();
        } else if (id == kCommandLine) {
            engine.run(Action::Line,true);
        } else if (id == kCommandAutostart) {
            settings.set_autostart(!settings.autostart_enabled());
        } else if (id == kCommandAbout) {
            MessageBoxW(nullptr,
                        L"RuSwitcher для Windows · бета\n\nДважды нажмите Ctrl, чтобы исправить слово или выделение.\nПовторите, чтобы отменить.\n\nТекст обрабатывается локально.",
                        L"RuSwitcher", MB_OK | MB_ICONINFORMATION);
        } else if (id == kCommandExit) {
            PostQuitMessage(0);
        } else if (id >= kFirstLayoutBase && id < kFirstLayoutBase + 90) {
            const std::size_t index = id - kFirstLayoutBase;
            if (index < settings.layouts().size()) {
                settings.set_first_layout(settings.layouts()[index].handle);
                engine.set_layout_pair(settings.first_layout(), settings.second_layout());
            }
        } else if (id >= kSecondLayoutBase && id < kSecondLayoutBase + 90) {
            const std::size_t index = id - kSecondLayoutBase;
            if (index < settings.layouts().size()) {
                settings.set_second_layout(settings.layouts()[index].handle);
                engine.set_layout_pair(settings.first_layout(), settings.second_layout());
            }
        }
    }

    ~Impl() {
        bind(false);
        if (visible) Shell_NotifyIconW(NIM_DELETE, &icon);
    }
};

Tray::Tray(HWND window, HINSTANCE instance, Engine& engine, Settings& settings) noexcept
    : impl_(new Impl(window, instance, engine, settings)) {
    impl_->taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
}
Tray::~Tray() { delete impl_; }
bool Tray::show() noexcept { impl_->bind(impl_->engine.enabled() && impl_->settings.options.hotkeys); return impl_->add(); }
bool Tray::handle(UINT message, WPARAM wparam, LPARAM lparam, LRESULT& result) noexcept {
    if (message==kSuggestExclusion && impl_->engine.has_suggestion()) {
        if (!impl_->visible || !SetTimer(impl_->window,kSuggestionTimer,30000,nullptr)) {
            impl_->engine.finish_suggestion(false);
            return true;
        }
        NOTIFYICONDATAW notice{};
        notice.cbSize=sizeof(notice);
        notice.hWnd=impl_->window;
        notice.uID=kIconId;
        notice.uFlags=NIF_INFO;
        notice.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
        lstrcpyW(notice.szInfoTitle,L"RuSwitcher · Автоисправление отменено");
        lstrcpyW(notice.szInfo,L"Больше не исправлять это слово? В течение 30 секунд выберите исключение в меню RuSwitcher.");
        Shell_NotifyIconW(NIM_MODIFY,&notice);
        return true;
    }
    if (message==WM_TIMER && wparam==kSuggestionTimer) {
        KillTimer(impl_->window,kSuggestionTimer);
        impl_->engine.finish_suggestion(false);
        return true;
    }
    if (message==WM_APP+3) {
        impl_->configure();
        return true;
    }
    if (message==WM_HOTKEY && wparam>=500 && wparam<506 && impl_->settings.options.hotkeys) {
        impl_->engine.shortcut(shortcuts[wparam-500]);
        return true;
    }
    if (message == impl_->taskbar_created) {
        impl_->visible = false;
        impl_->add();
        result = 0;
        return true;
    }
    if (message == kTrayMessage) {
        const UINT event = LOWORD(lparam);
        if (event == WM_CONTEXTMENU || event == WM_RBUTTONUP || event == WM_LBUTTONUP)
            impl_->show_menu();
        result = 0;
        return true;
    }
    if (message == WM_COMMAND) {
        impl_->command(LOWORD(wparam));
        result = 0;
        return true;
    }
    return false;
}
}  // namespace ruswitcher
