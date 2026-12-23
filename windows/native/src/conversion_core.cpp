#include "conversion_core.h"

namespace ruswitcher {

HKL paired_target_layout(HKL current, HKL first, HKL second) noexcept {
    if (!current || !first || !second || first == second) return nullptr;
    if (current == first) return second;
    if (current == second) return first;
    return nullptr;
}

std::size_t editing_length(const std::wstring& text) noexcept {
    std::size_t length{};
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (index + 1 < text.size() &&
            ((text[index]==L'\r' && text[index+1]==L'\n') ||
             (IS_HIGH_SURROGATE(text[index]) && IS_LOW_SURROGATE(text[index+1]))))
            ++index;
        ++length;
    }
    return length;
}

bool is_trailing_punctuation(wchar_t character) noexcept {
    switch (character) {
        case L',':
        case L'.':
        case L'!':
        case L'?':
        case L';':
        case L':':
        case L')':
            return true;
        default:
            return false;
    }
}

}  // namespace ruswitcher
