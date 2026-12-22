#include "../src/conversion_core.h"

#include <cstdint>
#include <iostream>

int main() {
    const auto english = reinterpret_cast<HKL>(std::uintptr_t{1});
    const auto russian = reinterpret_cast<HKL>(std::uintptr_t{2});
    const auto third = reinterpret_cast<HKL>(std::uintptr_t{3});
    using ruswitcher::paired_target_layout;
    using ruswitcher::editing_length;
    using ruswitcher::is_trailing_punctuation;

    if (paired_target_layout(english, english, russian) != russian ||
        paired_target_layout(russian, english, russian) != english ||
        paired_target_layout(third, english, russian) != nullptr ||
        paired_target_layout(english, english, english) != nullptr ||
        paired_target_layout(nullptr, english, russian) != nullptr ||
        editing_length(L"hello") != 5 || editing_length(L"a\r\nb") != 3 ||
        editing_length(L"a\nb") != 3 || editing_length(L"") != 0 ||
        !is_trailing_punctuation(L'.') || is_trailing_punctuation(L'a')) {
        std::cerr << "conversion core invariant failed\n";
        return 1;
    }
    return 0;
}
