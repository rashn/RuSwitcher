#pragma once

#include <windows.h>

namespace ruswitcher {

enum class InputSafety { Editable, Protected, Unknown };

struct InputTarget {
    HWND foreground{};
    HWND focused{};
    DWORD thread{};
};

bool capture_input_target(InputTarget& target) noexcept;
bool same_input_target(const InputTarget& left, const InputTarget& right) noexcept;
bool still_focused(const InputTarget& target) noexcept;
InputSafety inspect_native_edit(HWND focused) noexcept;
InputSafety inspect_input_target(InputTarget& target) noexcept;

}
