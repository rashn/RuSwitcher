#include "engine.h"

#include "clipboard.h"
#include "conversion_core.h"
#include "diagnostics.h"
#include "input_safety.h"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ruswitcher {
namespace {

constexpr ULONG_PTR kInjectedMarker = 0x52555357;
constexpr UINT kTriggerMessage = WM_APP + 1;
constexpr ULONGLONG kDoubleTapWindowMs = 350;

struct TypedKey {
    DWORD vk;
    DWORD scan;
    bool shift;
    bool caps;
};

bool is_control(DWORD vk) noexcept {
    return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL;
}

bool is_typing_key(DWORD vk) noexcept {
    return (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') ||
           (vk >= VK_OEM_1 && vk <= VK_OEM_3) ||
           (vk >= VK_OEM_4 && vk <= VK_OEM_8) || vk == VK_OEM_102;
}

bool is_boundary(DWORD vk) noexcept {
    return vk == VK_SPACE || vk == VK_RETURN || vk == VK_TAB || vk == VK_ESCAPE;
}

bool invalidates_buffer(DWORD vk) noexcept {
    switch (vk) {
        case VK_DELETE:
        case VK_INSERT:
        case VK_HOME:
        case VK_END:
        case VK_LEFT:
        case VK_UP:
        case VK_RIGHT:
        case VK_DOWN:
        case VK_PRIOR:
        case VK_NEXT:
            return true;
        default:
            return false;
    }
}

bool shortcut_modifier_down() noexcept {
    return (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0 ||
           (GetAsyncKeyState(VK_MENU) & 0x8000) != 0 ||
           (GetAsyncKeyState(VK_LWIN) & 0x8000) != 0 ||
           (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0;
}

bool useful_foreground(HWND window, HWND own_window) noexcept {
    if (!window || window == own_window || !IsWindow(window)) return false;
    DWORD process{};
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId()) return false;
    wchar_t class_name[64]{};
    GetClassNameW(window, class_name, static_cast<int>(std::size(class_name)));
    return lstrcmpW(class_name, L"Shell_TrayWnd") != 0 &&
           lstrcmpW(class_name, L"Shell_SecondaryTrayWnd") != 0 &&
           lstrcmpW(class_name, L"Progman") != 0 && lstrcmpW(class_name, L"WorkerW") != 0 &&
           lstrcmpW(class_name, L"#32768") != 0;
}

HKL current_layout() noexcept {
    const HWND foreground = GetForegroundWindow();
    const DWORD thread = GetWindowThreadProcessId(foreground, nullptr);
    return GetKeyboardLayout(thread);
}

HKL first_other_layout(HKL current) noexcept {
    const int count = GetKeyboardLayoutList(0, nullptr);
    if (count <= 1) return nullptr;

    std::vector<HKL> layouts(static_cast<std::size_t>(count));
    const int copied = GetKeyboardLayoutList(count, layouts.data());
    for (int index = 0; index < copied; ++index) {
        if (layouts[static_cast<std::size_t>(index)] != current)
            return layouts[static_cast<std::size_t>(index)];
    }
    return nullptr;
}

bool translate_key(const TypedKey& key, HKL layout, wchar_t& character) noexcept {
    std::array<BYTE, 256> state{};
    if (key.shift) state[VK_SHIFT] = 0x80;
    if (key.caps) state[VK_CAPITAL] = 0x01;

    wchar_t output[8]{};
    const int length = ToUnicodeEx(key.vk, key.scan, state.data(), output,
                                   static_cast<int>(std::size(output)), 0x4, layout);
    if (length < 1) return false;
    character = output[0];
    return true;
}

bool translate_keys(const std::vector<TypedKey>& keys, std::size_t count, HKL layout,
                    std::wstring& text) {
    text.clear();
    text.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        wchar_t character{};
        if (!translate_key(keys[index], layout, character)) return false;
        text.push_back(character);
    }
    return true;
}

bool is_letter(wchar_t character) noexcept {
    WORD type{};
    return GetStringTypeW(CT_CTYPE1, &character, 1, &type) && (type & C1_ALPHA) != 0;
}

void add_text_pair(std::vector<std::pair<wchar_t, wchar_t>>& pairs, DWORD vk, bool shift,
                   HKL source, HKL target) {
    const DWORD scan = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, source);
    const TypedKey key{vk, scan, shift, false};
    wchar_t from{};
    wchar_t to{};
    if (!translate_key(key, source, from) || !translate_key(key, target, to) || from == to ||
        !is_letter(from))
        return;
    for (const auto& pair : pairs)
        if (pair.first == from) return;
    pairs.emplace_back(from, to);
}

std::wstring convert_text(const std::wstring& text, HKL source, HKL target) {
    std::vector<std::pair<wchar_t, wchar_t>> pairs;
    pairs.reserve(96);
    for (DWORD vk = '0'; vk <= '9'; ++vk) {
        add_text_pair(pairs, vk, false, source, target);
        add_text_pair(pairs, vk, true, source, target);
    }
    for (DWORD vk = 'A'; vk <= 'Z'; ++vk) {
        add_text_pair(pairs, vk, false, source, target);
        add_text_pair(pairs, vk, true, source, target);
    }
    constexpr DWORD oem_keys[]{VK_OEM_1, VK_OEM_PLUS,  VK_OEM_COMMA, VK_OEM_MINUS,
                               VK_OEM_PERIOD, VK_OEM_2, VK_OEM_3,     VK_OEM_4,
                               VK_OEM_5,      VK_OEM_6, VK_OEM_7,     VK_OEM_8,
                               VK_OEM_102};
    for (const DWORD vk : oem_keys) {
        add_text_pair(pairs, vk, false, source, target);
        add_text_pair(pairs, vk, true, source, target);
    }

    std::wstring result = text;
    for (auto& character : result) {
        for (const auto& pair : pairs) {
            if (character == pair.first) {
                character = pair.second;
                break;
            }
        }
    }
    return result;
}

INPUT key_input(WORD vk, WORD scan, DWORD flags) noexcept {
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    input.ki.wScan = scan;
    input.ki.dwFlags = flags;
    input.ki.dwExtraInfo = kInjectedMarker;
    return input;
}

bool send_line_prefix_selection() noexcept {
    // macOS parity: convert only the text before the caret, never the suffix to its right.
    INPUT inputs[]{key_input(VK_SHIFT, 0, 0),
                   key_input(VK_HOME, 0, 0),
                   key_input(VK_HOME, 0, KEYEVENTF_KEYUP),
                   key_input(VK_SHIFT, 0, KEYEVENTF_KEYUP)};
    return SendInput(static_cast<UINT>(std::size(inputs)), inputs, sizeof(INPUT)) ==
           std::size(inputs);
}

bool replace_text(std::size_t characters_to_delete, const std::wstring& replacement) {
    std::vector<INPUT> inputs;
    inputs.reserve((characters_to_delete + replacement.size()) * 2);

    for (std::size_t index = 0; index < characters_to_delete; ++index) {
        inputs.push_back(key_input(VK_BACK, 0, 0));
        inputs.push_back(key_input(VK_BACK, 0, KEYEVENTF_KEYUP));
    }
    for (std::size_t index = 0; index < replacement.size(); ++index) {
        const wchar_t character = replacement[index];
        if (character == L'\r' || character == L'\n') {
            if (character == L'\r' && index + 1 < replacement.size() &&
                replacement[index + 1] == L'\n')
                ++index;
            inputs.push_back(key_input(VK_RETURN, 0, 0));
            inputs.push_back(key_input(VK_RETURN, 0, KEYEVENTF_KEYUP));
            continue;
        }
        inputs.push_back(key_input(0, static_cast<WORD>(character), KEYEVENTF_UNICODE));
        inputs.push_back(
            key_input(0, static_cast<WORD>(character), KEYEVENTF_UNICODE | KEYEVENTF_KEYUP));
    }

    if (inputs.empty()) return false;
    const UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    return sent == inputs.size();
}

void switch_layout(HKL layout) noexcept {
    const HWND foreground = GetForegroundWindow();
    if (foreground)
        PostMessageW(foreground, WM_INPUTLANGCHANGEREQUEST, 0,
                     reinterpret_cast<LPARAM>(layout));
}

}  // namespace

struct Engine::Impl {
    explicit Impl(HWND window) noexcept : message_window(window) {}

    HWND message_window{};
    HHOOK keyboard_hook{};
    HHOOK mouse_hook{};
    HWINEVENTHOOK foreground_hook{};
    HWINEVENTHOOK focus_hook{};
    std::vector<TypedKey> word;
    InputTarget word_owner{};
    HWND last_foreground{};
    bool enabled{true};
    HKL first_layout{};
    HKL second_layout{};

    bool control_down{};
    bool other_during_control{};
    ULONGLONG last_control_tap{};

    bool undo_available{};
    InputTarget undo_owner{};
    std::wstring screen_text;
    std::wstring alternate_text;
    HKL screen_layout{};
    HKL alternate_layout{};

    static Impl* instance;

    HKL target_layout(HKL current) const noexcept {
        if (first_layout && second_layout) {
            return paired_target_layout(current, first_layout, second_layout);
        }
        return first_other_layout(current);
    }

    void clear_word() noexcept {
        word.clear();
        word_owner = {};
    }

    void clear_all() noexcept {
        clear_word();
        undo_available = false;
        undo_owner = {};
        screen_text.clear();
        alternate_text.clear();
    }

    void on_key_down(DWORD vk, DWORD scan) {
        if (!enabled) return;
        if (is_control(vk)) {
            if (!control_down) {
                control_down = true;
                other_during_control = false;
            }
            return;
        }

        if (control_down) other_during_control = true;
        last_control_tap = 0;
        undo_available = false;

        if (vk == VK_BACK) {
            if (shortcut_modifier_down()) {
                clear_word();
            } else if (!word.empty()) {
                word.pop_back();
                if (word.empty()) word_owner = {};
            }
            return;
        }

        if (is_boundary(vk)) {
            clear_word();
            undo_available = false;
            return;
        }

        if (is_typing_key(vk)) {
            if (shortcut_modifier_down()) {
                clear_all();
                return;
            }
            InputTarget current;
            if (!capture_input_target(current)) {
                clear_all();
                return;
            }
            if (word_owner.foreground && !same_input_target(word_owner, current)) clear_word();
            if (word.empty()) word_owner = current;

            const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool caps = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
            word.push_back(TypedKey{vk, scan, shift, caps});
        } else if (invalidates_buffer(vk)) {
            clear_all();
        }
    }

    void on_key_up(DWORD vk) noexcept {
        if (!enabled) return;
        if (!is_control(vk)) return;
        const bool tap = control_down && !other_during_control;
        control_down = false;
        other_during_control = false;
        if (!tap) return;

        const ULONGLONG now = GetTickCount64();
        if (last_control_tap && now - last_control_tap <= kDoubleTapWindowMs) {
            last_control_tap = 0;
            PostMessageW(message_window, kTriggerMessage, 0, 0);
        } else {
            last_control_tap = now;
        }
    }

    static LRESULT CALLBACK keyboard_proc(int code, WPARAM message, LPARAM data) noexcept {
        if (code == HC_ACTION && instance) {
            const auto* key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
            if (key->dwExtraInfo != kInjectedMarker) {
                if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN)
                    instance->on_key_down(key->vkCode, key->scanCode);
                else if (message == WM_KEYUP || message == WM_SYSKEYUP)
                    instance->on_key_up(key->vkCode);
            }
        }
        return CallNextHookEx(instance ? instance->keyboard_hook : nullptr, code, message, data);
    }

    static LRESULT CALLBACK mouse_proc(int code, WPARAM message, LPARAM data) noexcept {
        if (code == HC_ACTION && instance &&
            (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN ||
             message == WM_MBUTTONDOWN)) {
            instance->clear_all();
        }
        return CallNextHookEx(instance ? instance->mouse_hook : nullptr, code, message, data);
    }

    static void CALLBACK window_event_proc(HWINEVENTHOOK, DWORD event, HWND window, LONG,
                                           LONG, DWORD, DWORD) noexcept {
        if (!instance) return;
        if (event == EVENT_SYSTEM_FOREGROUND) {
            if (useful_foreground(window, instance->message_window))
                instance->last_foreground = window;
            instance->clear_all();
            return;
        }

        // Tab can move between two fields without a mouse click or a foreground-window change.
        // Only accept focus events that belong to the active top-level window; background UIA
        // traffic must not invalidate a word the user is currently typing elsewhere.
        if (event == EVENT_OBJECT_FOCUS && window) {
            const HWND root = GetAncestor(window, GA_ROOT);
            if (root && root == GetForegroundWindow() &&
                ((instance->word_owner.foreground && !still_focused(instance->word_owner)) ||
                 (instance->undo_available && !still_focused(instance->undo_owner))))
                instance->clear_all();
        }
    }

    bool install() noexcept {
        instance = this;
        const HWND foreground = GetForegroundWindow();
        if (useful_foreground(foreground, message_window)) last_foreground = foreground;
        const HINSTANCE module = GetModuleHandleW(nullptr);
        keyboard_hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard_proc, module, 0);
        if (!keyboard_hook) return false;
        mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, mouse_proc, module, 0);
        if (!mouse_hook) {
            UnhookWindowsHookEx(keyboard_hook);
            keyboard_hook = nullptr;
            return false;
        }
        foreground_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                                          nullptr, window_event_proc, 0, 0,
                                          WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        focus_hook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, nullptr,
                                     window_event_proc, 0, 0,
                                     WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (!foreground_hook || !focus_hook) {
            if (focus_hook) UnhookWinEvent(focus_hook);
            if (foreground_hook) UnhookWinEvent(foreground_hook);
            UnhookWindowsHookEx(mouse_hook);
            UnhookWindowsHookEx(keyboard_hook);
            focus_hook = nullptr;
            foreground_hook = nullptr;
            mouse_hook = nullptr;
            keyboard_hook = nullptr;
            return false;
        }
        return true;
    }

    bool convert_selection(bool permit_undo, const InputTarget& input) noexcept {
        if (!still_focused(input)) return false;
        const HKL source = current_layout();
        const HKL target = target_layout(source);
        if (!source || !target) return false;

        ClipboardSnapshot clipboard;
        if (!clipboard.capture()) {
            log_event(L"selection failed: snapshot");
            return false;
        }
        if (clipboard.sequence() != GetClipboardSequenceNumber()) return false;
        std::wstring selected;
        DWORD copied_sequence{};
        if (!copy_current_selection(input, clipboard.sequence(), selected, copied_sequence)) {
            log_event(L"selection failed: copy");
            clipboard.restore_if_unchanged(copied_sequence);
            return false;
        }
        std::wstring converted = convert_text(selected, source, target);
        if (converted == selected) {
            log_event(L"selection failed: mapping no-op");
            clipboard.restore_if_unchanged(copied_sequence);
            return false;
        }
        if (!still_focused(input) || !clipboard.restore_if_unchanged(copied_sequence)) {
            log_event(L"selection failed: restore");
            return false;
        }
        if (!still_focused(input)) return false;
        if (!replace_text(0, converted)) {
            log_event(L"selection failed: inject");
            return false;
        }
        switch_layout(target);

        if (permit_undo) {
            screen_text = std::move(converted);
            alternate_text = std::move(selected);
            screen_layout = target;
            alternate_layout = source;
            undo_available = true;
            undo_owner = input;
        }
        return true;
    }

    void convert_or_undo() noexcept {
        if (!enabled) return;
        InputTarget input;
        if (inspect_input_target(input) != InputSafety::Editable) {
            log_event(L"trigger blocked: protected or unknown field");
            clear_all();
            return;
        }

        if (undo_available) {
            if (!same_input_target(input, undo_owner)) {
                clear_all();
                return;
            }
            if (replace_text(editing_length(screen_text), alternate_text)) {
                switch_layout(alternate_layout);
                std::swap(screen_text, alternate_text);
                std::swap(screen_layout, alternate_layout);
            }
            return;
        }

        if (word.empty() || !same_input_target(word_owner, input)) {
            clear_word();
            convert_selection(true, input);
            return;
        }

        const HKL source = current_layout();
        const HKL target = target_layout(source);
        if (!source || !target) return;

        std::size_t core_count = word.size();
        std::wstring suffix;
        while (core_count > 0) {
            wchar_t source_character{};
            if (!translate_key(word[core_count - 1], source, source_character) ||
                !is_trailing_punctuation(source_character))
                break;
            suffix.insert(suffix.begin(), source_character);
            --core_count;
        }
        if (core_count == 0) return;

        std::wstring original;
        std::wstring converted;
        if (!translate_keys(word, core_count, source, original) ||
            !translate_keys(word, core_count, target, converted) || converted.empty())
            return;
        original += suffix;
        converted += suffix;
        if (original == converted) return;

        if (!still_focused(input)) return;
        if (!replace_text(word.size(), converted)) return;
        switch_layout(target);

        screen_text = std::move(converted);
        alternate_text = std::move(original);
        screen_layout = target;
        alternate_layout = source;
        undo_available = true;
        undo_owner = input;
        clear_word();
    }

    void convert_line() noexcept {
        if (!enabled) return;
        clear_all();
        if (last_foreground && IsWindow(last_foreground)) {
            SetForegroundWindow(last_foreground);
            Sleep(80);
        }
        InputTarget input;
        if (inspect_input_target(input) != InputSafety::Editable) return;
        if (!send_line_prefix_selection()) return;
        Sleep(90);
        if (still_focused(input)) convert_selection(true, input);
    }

    ~Impl() {
        if (focus_hook) UnhookWinEvent(focus_hook);
        if (foreground_hook) UnhookWinEvent(foreground_hook);
        if (mouse_hook) UnhookWindowsHookEx(mouse_hook);
        if (keyboard_hook) UnhookWindowsHookEx(keyboard_hook);
        if (instance == this) instance = nullptr;
    }
};

Engine::Impl* Engine::Impl::instance = nullptr;

Engine::Engine(HWND message_window) noexcept : impl_(new Impl(message_window)) {}
Engine::~Engine() { delete impl_; }
bool Engine::install() noexcept { return impl_->install(); }
void Engine::convert_or_undo() noexcept { impl_->convert_or_undo(); }
void Engine::convert_line() noexcept { impl_->convert_line(); }
void Engine::set_enabled(bool enabled) noexcept {
    impl_->enabled = enabled;
    if (!enabled) impl_->clear_all();
}
bool Engine::enabled() const noexcept { return impl_->enabled; }
void Engine::set_layout_pair(HKL first, HKL second) noexcept {
    impl_->first_layout = first;
    impl_->second_layout = second;
    impl_->clear_all();
}
void Engine::remember_foreground() noexcept {
    const HWND current = GetForegroundWindow();
    if (useful_foreground(current, impl_->message_window)) impl_->last_foreground = current;
}

}  // namespace ruswitcher
