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
           (!lstrcmpiW(class_name,L"Edit") || !_wcsnicmp(class_name,L"RichEdit",8));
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

InputSafety inspect_native_edit(HWND focused) noexcept {
    if (!native_edit(focused) || !IsWindowEnabled(focused)) return InputSafety::Unknown;
    const auto style=GetWindowLongPtrW(focused,GWL_STYLE);
    if (!style || (style & ES_READONLY)) return InputSafety::Unknown;
    if (style & kPasswordStyle) return InputSafety::Protected;
    DWORD_PTR mask{};
    if (!SendMessageTimeoutW(focused,EM_GETPASSWORDCHAR,0,0,
                             SMTO_ABORTIFHUNG|SMTO_BLOCK,100,&mask)) return InputSafety::Unknown;
    return mask ? InputSafety::Protected : InputSafety::Editable;
}

InputSafety inspect_input_target(InputTarget& target) noexcept {
    if (!capture_input_target(target) || !IsWindowEnabled(target.focused)) return InputSafety::Unknown;
    if (native_edit(target.focused)) {
        const auto state=inspect_native_edit(target.focused);
        return still_focused(target) ? state : InputSafety::Unknown;
    }

    Microsoft::WRL::ComPtr<IUIAutomation> automation;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation))))
        return InputSafety::Unknown;
    Microsoft::WRL::ComPtr<IUIAutomationElement> element;
    if (FAILED(automation->GetFocusedElement(&element)) || !element)
        return InputSafety::Unknown;
    BOOL is_password = FALSE;
    if (FAILED(element->get_CurrentIsPassword(&is_password)))
        return InputSafety::Unknown;
    CONTROLTYPEID type{};
    if (FAILED(element->get_CurrentControlType(&type)) ||
        (type!=UIA_EditControlTypeId && type!=UIA_DocumentControlTypeId)) return InputSafety::Unknown;
    Microsoft::WRL::ComPtr<IUIAutomationValuePattern> value;
    BOOL readonly=TRUE;
    if (SUCCEEDED(element->GetCurrentPatternAs(UIA_ValuePatternId,IID_PPV_ARGS(&value))) && value) {
        if (FAILED(value->get_CurrentIsReadOnly(&readonly)) || readonly) return InputSafety::Unknown;
    } else if (type==UIA_DocumentControlTypeId) return InputSafety::Unknown;
    if (!still_focused(target)) return InputSafety::Unknown;
    return is_password ? InputSafety::Protected : InputSafety::Editable;
}
}
