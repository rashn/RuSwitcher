#include "settings.h"

#include <algorithm>
#include <vector>

namespace ruswitcher {
namespace {

constexpr wchar_t kSettingsKey[] = L"Software\\RuSwitcher";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"RuSwitcher";

HKEY open_settings(REGSAM access) noexcept {
    HKEY key{};
    return RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, nullptr, 0, access, nullptr,
                           &key, nullptr) == ERROR_SUCCESS
               ? key
               : nullptr;
}

ULONG_PTR read_layout(HKEY key, const wchar_t* name) noexcept {
    ULONGLONG value{};
    DWORD type{};
    DWORD size = sizeof(value);
    return RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&value), &size) ==
                       ERROR_SUCCESS &&
                   type == REG_QWORD
               ? static_cast<ULONG_PTR>(value)
               : 0;
}

HKL match_layout(ULONG_PTR saved, const std::vector<LayoutChoice>& layouts) noexcept {
    if (!saved) return nullptr;
    for (const auto& layout : layouts) {
        const ULONG_PTR raw = reinterpret_cast<ULONG_PTR>(layout.handle);
        if (raw == saved || static_cast<DWORD>(raw) == static_cast<DWORD>(saved))
            return layout.handle;
    }
    return nullptr;
}

std::wstring layout_name(HKL layout) {
    const LANGID language = LOWORD(reinterpret_cast<ULONG_PTR>(layout));
    wchar_t locale_name[LOCALE_NAME_MAX_LENGTH]{};
    wchar_t display_name[128]{};
    if (LCIDToLocaleName(MAKELCID(language, SORT_DEFAULT), locale_name,
                         LOCALE_NAME_MAX_LENGTH, 0) &&
        GetLocaleInfoEx(locale_name, LOCALE_SNATIVEDISPLAYNAME, display_name,
                        static_cast<int>(std::size(display_name))))
        return display_name;
    wchar_t fallback[16]{};
    wsprintfW(fallback,L"HKL %08X",static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(layout)));
    return fallback;
}

}  // namespace

Settings::Settings() noexcept {
    const int count = GetKeyboardLayoutList(0, nullptr);
    if (count > 0) {
        std::vector<HKL> handles(static_cast<std::size_t>(count));
        const int actual = GetKeyboardLayoutList(count, handles.data());
        for (int index = 0; index < actual; ++index)
            layouts_.push_back({handles[static_cast<std::size_t>(index)],
                                layout_name(handles[static_cast<std::size_t>(index)])});
        for (auto& choice:layouts_) {
            const auto code=static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(choice.handle));
            const auto duplicates=std::count_if(layouts_.begin(),layouts_.end(),[code](const auto& other) {
                return LOWORD(reinterpret_cast<ULONG_PTR>(other.handle))==LOWORD(code);
            });
            if (duplicates>1) {
                wchar_t variant[16]{};
                wsprintfW(variant,L" · %08X",code);
                choice.name+=variant;
            }
        }
    }

    HKEY key = open_settings(KEY_QUERY_VALUE);
    ULONG_PTR saved_first{};
    ULONG_PTR saved_second{};
    if (key) {
        auto number=[&](const wchar_t* name,DWORD fallback=0) {
            DWORD value{},bytes=sizeof(value);
            return RegGetValueW(key,nullptr,name,RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS
                   ? value : fallback;
        };
        auto string=[&](const wchar_t* name) {
            wchar_t value[4096]{};
            DWORD bytes=sizeof(value);
            if (RegGetValueW(key,nullptr,name,RRF_RT_REG_SZ,nullptr,value,&bytes)!=ERROR_SUCCESS)
                return Text{};
            return Text(value);
        };
        options.automatic=number(L"AutoSpace")!=0;
        options.two_caps=number(L"TwoCaps")!=0;
        options.typos=number(L"Typos")!=0;
        options.remember=number(L"RememberLayout")!=0;
        options.hotkeys=number(L"ExtraHotkeys")!=0;
        options.expansions=number(L"Expansions")!=0;
        options.suggest=number(L"SuggestExclusion")!=0;
        options.hide_tray=number(L"HideTray")!=0;
        const auto mode=number(L"SelectionMode");
        if (mode<=2) options.mode=static_cast<Mode>(mode);
        const auto trigger=number(L"Trigger");
        if (trigger==VK_LCONTROL || trigger==VK_RCONTROL) options.trigger=trigger;
        language=find_language(string(L"UILanguage"));
        options.deny=string(L"Never");
        options.always=string(L"Always");
        options.apps=string(L"ExcludedApps");
        options.abbreviations=string(L"Abbreviations");
        DWORD enabled_value = 1;
        DWORD type{};
        DWORD size = sizeof(enabled_value);
        if (RegQueryValueExW(key, L"Enabled", nullptr, &type,
                            reinterpret_cast<BYTE*>(&enabled_value), &size) == ERROR_SUCCESS &&
            type == REG_DWORD)
            enabled_ = enabled_value != 0;
        saved_first = read_layout(key, L"FirstLayout");
        saved_second = read_layout(key, L"SecondLayout");
        RegCloseKey(key);
    }

    first_layout_ = match_layout(saved_first, layouts_);
    second_layout_ = match_layout(saved_second, layouts_);
    if (!first_layout_) {
        for (const auto& layout : layouts_)
            if (PRIMARYLANGID(LOWORD(reinterpret_cast<ULONG_PTR>(layout.handle))) == LANG_ENGLISH) {
                first_layout_ = layout.handle;
                break;
            }
    }
    if (!first_layout_ && !layouts_.empty()) first_layout_ = layouts_[0].handle;
    if (second_layout_==first_layout_) second_layout_=nullptr;
    if (!second_layout_) {
        for (const auto& layout : layouts_)
            if (layout.handle != first_layout_ &&
                PRIMARYLANGID(LOWORD(reinterpret_cast<ULONG_PTR>(layout.handle))) == LANG_RUSSIAN) {
                second_layout_ = layout.handle;
                break;
            }
    }
    if (!second_layout_)
        for (const auto& layout : layouts_)
            if (layout.handle != first_layout_) {
                second_layout_ = layout.handle;
                break;
            }
}

void Settings::save_options() const noexcept {
    HKEY key=open_settings(KEY_SET_VALUE);
    if (!key) return;
    auto number=[&](const wchar_t* name,DWORD value) {
        RegSetValueExW(key,name,0,REG_DWORD,reinterpret_cast<const BYTE*>(&value),sizeof(value));
    };
    auto string=[&](const wchar_t* name,const Text& value) {
        RegSetValueExW(key,name,0,REG_SZ,reinterpret_cast<const BYTE*>(value.c_str()),
                       static_cast<DWORD>((value.size()+1)*sizeof(wchar_t)));
    };
    number(L"AutoSpace",options.automatic);
    number(L"TwoCaps",options.two_caps);
    number(L"Typos",options.typos);
    number(L"RememberLayout",options.remember);
    number(L"ExtraHotkeys",options.hotkeys);
    number(L"Expansions",options.expansions);
    number(L"SuggestExclusion",options.suggest);
    number(L"HideTray",options.hide_tray);
    number(L"SelectionMode",static_cast<DWORD>(options.mode));
    number(L"Trigger",options.trigger);
    string(L"UILanguage",language ? language->code : L"");
    string(L"Never",options.deny);
    string(L"Always",options.always);
    string(L"ExcludedApps",options.apps);
    string(L"Abbreviations",options.abbreviations);
    RegCloseKey(key);
}

bool Settings::exclude_word(View word) {
    if (word.empty() || word.size()>64 || word.find_first_of(L"\r\n\t ,;")!=View::npos ||
        listed(options.deny,word) || options.deny.size()+word.size()+1>4095) return false;
    if (!options.deny.empty()) options.deny+=L" ";
    options.deny+=word;
    save_options();
    return true;
}

void Settings::set_enabled(bool value) noexcept {
    enabled_ = value;
    HKEY key = open_settings(KEY_SET_VALUE);
    if (!key) return;
    const DWORD stored = value ? 1 : 0;
    RegSetValueExW(key, L"Enabled", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&stored),
                   sizeof(stored));
    RegCloseKey(key);
}

void Settings::save_layout(const wchar_t* name, HKL value) noexcept {
    HKEY key = open_settings(KEY_SET_VALUE);
    if (!key) return;
    const ULONGLONG stored = reinterpret_cast<ULONG_PTR>(value);
    RegSetValueExW(key, name, 0, REG_QWORD, reinterpret_cast<const BYTE*>(&stored),
                   sizeof(stored));
    RegCloseKey(key);
}

void Settings::set_first_layout(HKL value) noexcept {
    value=match_layout(reinterpret_cast<ULONG_PTR>(value),layouts_);
    if (!value || value==first_layout_ || !second_layout_) return;
    if (value==second_layout_) {
        second_layout_=first_layout_;
        save_layout(L"SecondLayout",second_layout_);
    }
    first_layout_ = value;
    save_layout(L"FirstLayout", value);
}

void Settings::set_second_layout(HKL value) noexcept {
    value=match_layout(reinterpret_cast<ULONG_PTR>(value),layouts_);
    if (!value || value==second_layout_ || !second_layout_) return;
    if (value==first_layout_) {
        first_layout_=second_layout_;
        save_layout(L"FirstLayout",first_layout_);
    }
    second_layout_ = value;
    save_layout(L"SecondLayout", value);
}

bool Settings::autostart_enabled() const noexcept {
    HKEY key{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    DWORD size{};
    const bool exists = RegQueryValueExW(key, kRunValue, nullptr, nullptr, nullptr, &size) ==
                        ERROR_SUCCESS;
    RegCloseKey(key);
    return exists;
}

bool Settings::set_autostart(bool enabled) noexcept {
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
        return false;
    LONG result{};
    if (enabled) {
        wchar_t path[MAX_PATH]{};
        if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) {
            RegCloseKey(key);
            return false;
        }
        std::wstring command = L"\"" + std::wstring(path) + L"\"";
        result = RegSetValueExW(key, kRunValue, 0, REG_SZ,
                                reinterpret_cast<const BYTE*>(command.c_str()),
                                static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
        result = RegDeleteValueW(key, kRunValue);
        if (result == ERROR_FILE_NOT_FOUND) result = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

}  // namespace ruswitcher
