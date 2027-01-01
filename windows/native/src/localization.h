#pragma once

#include <span>
#include <string_view>

namespace ruswitcher {

// Stable language codes are stored in settings, never combo-box indices.
struct Language {
    const wchar_t* code;
    const wchar_t* name;
    const wchar_t* language;
    const wchar_t* system;
    const wchar_t* trigger;
    const wchar_t* mode;
    const wchar_t* after;
    const wchar_t* fix;
    const wchar_t* caps;
    const wchar_t* typos;
    const wchar_t* expand;
    const wchar_t* pass;
    const wchar_t* remember;
    const wchar_t* hotkeys;
    const wchar_t* keys1;
    const wchar_t* keys2;
    const wchar_t* never;
    const wchar_t* always;
    const wchar_t* apps;
    const wchar_t* abbreviations;
    const wchar_t* suggest;
    const wchar_t* hide;
    const wchar_t* exitApp;
    const wchar_t* save;
    const wchar_t* cancel;
    const wchar_t* both;
    const wchar_t* left;
    const wchar_t* right;
    const wchar_t* smart;
    const wchar_t* current;
    const wchar_t* flip;
    const wchar_t* active;
    const wchar_t* paused;
    const wchar_t* enabled;
    const wchar_t* line;
    const wchar_t* changeCase;
    const wchar_t* switchLayout;
    const wchar_t* exclude;
    const wchar_t* lastUndo;
    const wchar_t* preferences;
    const wchar_t* first;
    const wchar_t* second;
    const wchar_t* autostart;
    const wchar_t* about;
    const wchar_t* quit;
    const wchar_t* conflict;
    const wchar_t* retry;
    const wchar_t* cannotOpen;
    const wchar_t* iconError;
    const wchar_t* hookError;
    const wchar_t* aboutText;
    const wchar_t* undone;
    const wchar_t* prompt;
};

std::span<const Language> languages() noexcept;
const Language* find_language(std::wstring_view code) noexcept;
const Language& default_language(std::wstring_view locale) noexcept;
const Language& system_language() noexcept;

}  // namespace ruswitcher
