#include "input_safety.h"

#include <objbase.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <iterator>

namespace ruswitcher {
namespace {
constexpr LONG_PTR kPasswordStyle = ES_PASSWORD;

bool native_edit(HWND focused) noexcept {
    wchar_t class_name[64]{};
    return focused && GetClassNameW(focused, class_name, static_cast<int>(std::size(class_name))) &&
           lstrcmpiW(class_name, L"Edit") == 0;
}
}

bool capture_input_target(InputTarget& target) noexcept {
    target = {};
    const HWND foreground = GetForegroundWindow();
    if (!foreground || !IsWindow(foreground)) return false;
    const DWORD thread = GetWindowThreadProcessId(foreground, nullptr);
    if (!thread) return false;
    GUITHREADINFO gui{sizeof(gui)};
    if (!GetGUIThreadInfo(thread, &gui) || !gui.hwndFocus || !IsWindow(gui.hwndFocus))
        return false;
    target = {foreground, gui.hwndFocus, thread};
    return true;
}

bool same_input_target(const InputTarget& left, const InputTarget& right) noexcept {
    return left.foreground && left.foreground == right.foreground && left.focused &&
           left.focused == right.focused && left.thread && left.thread == right.thread;
}

bool still_focused(const InputTarget& target) noexcept {
    InputTarget current;
    return capture_input_target(current) && same_input_target(current, target);
}

InputSafety inspect_input_target(InputTarget& target) noexcept {
    if (!capture_input_target(target)) return InputSafety::Unknown;
    const bool edit = native_edit(target.focused);
    if (edit && (GetWindowLongPtrW(target.focused, GWL_STYLE) & kPasswordStyle) != 0)
        return InputSafety::Protected;

    Microsoft::WRL::ComPtr<IUIAutomation> automation;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation))))
        return edit ? InputSafety::Editable : InputSafety::Unknown;
    Microsoft::WRL::ComPtr<IUIAutomationElement> element;
    if (FAILED(automation->GetFocusedElement(&element)) || !element)
        return edit ? InputSafety::Editable : InputSafety::Unknown;
    BOOL is_password = FALSE;
    if (FAILED(element->get_CurrentIsPassword(&is_password)))
        return edit ? InputSafety::Editable : InputSafety::Unknown;
    if (!still_focused(target)) return InputSafety::Unknown;
    return is_password ? InputSafety::Protected : InputSafety::Editable;
}
}
