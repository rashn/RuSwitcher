#include "preferences.h"

#include "settings.h"

namespace ruswitcher {
namespace {
constexpr DWORD triggers[]{VK_CONTROL,VK_LCONTROL,VK_RCONTROL};
constexpr int kLanguage = 1017;

const Language* selection(HWND dialog) {
    const auto index = SendDlgItemMessageW(dialog, kLanguage, CB_GETCURSEL, 0, 0);
    return index > 0 && static_cast<size_t>(index) <= languages().size()
        ? &languages()[index - 1] : nullptr;
}

void choices(HWND dialog, int id, std::initializer_list<const wchar_t*> items) {
    const auto index = SendDlgItemMessageW(dialog, id, CB_GETCURSEL, 0, 0);
    SendDlgItemMessageW(dialog, id, CB_RESETCONTENT, 0, 0);
    for (auto item : items)
        SendDlgItemMessageW(dialog, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
    if (index >= 0) SendDlgItemMessageW(dialog, id, CB_SETCURSEL, index, 0);
}

// Preview only: never reinitialize edits, checkboxes, or the open language list.
void translate(HWND dialog, const Language& t) {
    const struct { int id; const wchar_t* text; } captions[]{
        {1020,t.language}, {1021,t.trigger}, {1022,t.mode}, {1023,t.after},
        {1003,t.fix}, {1004,t.caps}, {1005,t.typos}, {1006,t.expand}, {1024,t.pass},
        {1007,t.remember}, {1008,t.hotkeys}, {1025,t.keys1}, {1026,t.keys2},
        {1027,t.never}, {1028,t.always}, {1029,t.apps}, {1030,t.abbreviations},
        {1014,t.suggest}, {1015,t.hide}, {1016,t.exitApp}, {IDOK,t.save}, {IDCANCEL,t.cancel}
    };
    for (auto [id, text] : captions) SetDlgItemTextW(dialog, id, text);
    choices(dialog, 1001, {t.both,t.left,t.right});
    choices(dialog, 1002, {t.smart,t.current,t.flip});
}

void init_languages(HWND dialog, const Settings& settings) {
    const auto& system = system_language();
    const Text label = Text(settings.ui().system) + L" · " + system.name;
    SendDlgItemMessageW(dialog, kLanguage, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    WPARAM selected = 0;
    for (const auto& language : languages()) {
        auto index = SendDlgItemMessageW(dialog, kLanguage, CB_ADDSTRING, 0,
                                         reinterpret_cast<LPARAM>(language.name));
        if (&language == settings.language) selected = index;
    }
    SendDlgItemMessageW(dialog, kLanguage, CB_SETCURSEL, selected, 0);
    translate(dialog, settings.ui());
}
}  // namespace

INT_PTR CALLBACK preferences(HWND dialog,UINT msg,WPARAM wp,LPARAM lp) {
    auto* settings=reinterpret_cast<Settings*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (msg==WM_INITDIALOG) {
        auto& context=*reinterpret_cast<PreferencesContext*>(lp);
        context.dialog=dialog;
        SetWindowLongPtrW(dialog,DWLP_USER,reinterpret_cast<LONG_PTR>(&context.settings));
        const auto& opt=context.settings.options;
        CheckDlgButton(dialog,1014,opt.suggest?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(dialog,1015,opt.hide_tray?BST_CHECKED:BST_UNCHECKED);
        init_languages(dialog, context.settings);
        int index=0;
        for (int i=0;i<3;++i) if (opt.trigger==triggers[i]) index=i;
        SendDlgItemMessageW(dialog,1001,CB_SETCURSEL,index,0);
        SendDlgItemMessageW(dialog,1002,CB_SETCURSEL,static_cast<WPARAM>(opt.mode),0);
        int id=1003;
        for (bool on:{opt.automatic,opt.two_caps,opt.typos,opt.expansions,opt.remember,opt.hotkeys})
            CheckDlgButton(dialog,id++,on?BST_CHECKED:BST_UNCHECKED);
        id=1010;
        for (auto* field:{&opt.deny,&opt.always,&opt.apps,&opt.abbreviations}) {
            SendDlgItemMessageW(dialog,id,EM_SETLIMITTEXT,4095,0);
            SetDlgItemTextW(dialog,id++,field->c_str());
        }
        return TRUE;
    }
    if (msg!=WM_COMMAND || !settings) return FALSE;
    if (LOWORD(wp)==kLanguage && (HIWORD(wp)==CBN_SELCHANGE || HIWORD(wp)==CBN_CLOSEUP)) {
        const auto* chosen=selection(dialog);
        translate(dialog, chosen ? *chosen : system_language());
        return TRUE;
    }
    if (LOWORD(wp)==IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    if (LOWORD(wp)==1016) { EndDialog(dialog,1016); return TRUE; }
    if (LOWORD(wp)!=IDOK) return FALSE;
    auto& opt=settings->options;
    auto trigger=SendDlgItemMessageW(dialog,1001,CB_GETCURSEL,0,0);
    auto mode=SendDlgItemMessageW(dialog,1002,CB_GETCURSEL,0,0);
    if (trigger<0 || trigger>2 || mode<0 || mode>2) return TRUE;
    settings->language=selection(dialog);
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
}  // namespace ruswitcher
