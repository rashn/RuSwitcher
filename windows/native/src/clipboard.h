#pragma once

#include <windows.h>
#include "input_safety.h"

#include <string>

namespace ruswitcher {

class ClipboardSnapshot {
public:
    ClipboardSnapshot() noexcept;
    ~ClipboardSnapshot();

    ClipboardSnapshot(const ClipboardSnapshot&) = delete;
    ClipboardSnapshot& operator=(const ClipboardSnapshot&) = delete;

    bool capture() noexcept;
    DWORD sequence() const noexcept;
    bool restore_if_unchanged(DWORD expected_sequence) noexcept;

private:
    struct Impl;
    Impl* impl_;
};

bool copy_current_selection(const InputTarget& target, DWORD expected_sequence, std::wstring& text,
                            DWORD& copied_sequence) noexcept;

}  // namespace ruswitcher
