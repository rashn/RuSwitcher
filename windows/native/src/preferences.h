#pragma once

#include <windows.h>

namespace ruswitcher {
class Settings;
struct PreferencesContext {
    Settings& settings;
    HWND dialog{};
};
INT_PTR CALLBACK preferences(HWND dialog, UINT msg, WPARAM wp, LPARAM lp);
}  // namespace ruswitcher
