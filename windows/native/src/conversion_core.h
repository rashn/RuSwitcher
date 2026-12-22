#pragma once

#include <windows.h>

#include <cstddef>
#include <string>

namespace ruswitcher {

// Never silently switch to a third layout when the user configured a pair.
HKL paired_target_layout(HKL current, HKL first, HKL second) noexcept;
std::size_t editing_length(const std::wstring& text) noexcept;
bool is_trailing_punctuation(wchar_t character) noexcept;

}  // namespace ruswitcher
