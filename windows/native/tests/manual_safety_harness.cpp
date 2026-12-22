// Test-only Win32 window. Use synthetic text, never real passwords.
#include <windows.h>

namespace {
HWND normal_count{};
HWND protected_count{};

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_CREATE) {
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        CreateWindowW(L"STATIC", L"Normal field (synthetic text only)", WS_CHILD | WS_VISIBLE,
                      18, 14, 460, 24, window, nullptr, instance, nullptr);
        const HWND normal = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                             18, 42, 500, 28, window,
                                             reinterpret_cast<HMENU>(101), instance, nullptr);
        normal_count = CreateWindowW(L"STATIC", L"Normal length: 0", WS_CHILD | WS_VISIBLE,
                                     18, 76, 460, 24, window, nullptr, instance, nullptr);
        CreateWindowW(L"STATIC", L"Protected field (synthetic text only)", WS_CHILD | WS_VISIBLE,
                      18, 110, 460, 24, window, nullptr, instance, nullptr);
        CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD,
                        18, 138, 500, 28, window, reinterpret_cast<HMENU>(102), instance, nullptr);
        protected_count = CreateWindowW(L"STATIC", L"Protected length: 0", WS_CHILD | WS_VISIBLE,
                                        18, 172, 460, 24, window, nullptr, instance, nullptr);
        SetFocus(normal);
        return 0;
    }
    if (message == WM_COMMAND && HIWORD(wparam) == EN_CHANGE) {
        wchar_t label[64]{};
        const int length = GetWindowTextLengthW(reinterpret_cast<HWND>(lparam));
        const bool protected_field = LOWORD(wparam) == 102;
        wsprintfW(label, protected_field ? L"Protected length: %d" : L"Normal length: %d", length);
        SetWindowTextW(protected_field ? protected_count : normal_count, label);
        return 0;
    }
    if (message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    WNDCLASSW type{};
    type.lpfnWndProc = window_proc;
    type.hInstance = instance;
    type.lpszClassName = L"RuSwitcher.SafetyHarness";
    type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    if (!RegisterClassW(&type)) return 1;
    const HWND window = CreateWindowW(type.lpszClassName, L"RuSwitcher input safety test",
                                      WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 550, 265,
                                      nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    ShowWindow(window, show);
    UpdateWindow(window);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
