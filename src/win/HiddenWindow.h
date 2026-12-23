#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <string>

namespace snip {

enum class Hears {
    Messages,    // only those that are sent to it
    Broadcasts,  // also what Windows tells every window, and it can come to the front for a menu
};

// A window that is never shown. `self` is kept in GWLP_USERDATA for `handler`, which gets the first
// messages without it. The caller destroys the window, on the same thread.
[[nodiscard]] inline HWND makeHiddenWindow(const std::wstring& className, WNDPROC handler, void* self, Hears hears) {
    WNDCLASSW description{};
    description.lpfnWndProc = handler;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = className.c_str();
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    const bool isReal = hears == Hears::Broadcasts;
    HWND const window = CreateWindowExW(isReal ? WS_EX_TOOLWINDOW : 0, className.c_str(), L"", isReal ? WS_POPUP : 0, 0, 0,
                                        0, 0, isReal ? nullptr : HWND_MESSAGE, nullptr, description.hInstance, nullptr);
    if (!window) {
        throwLastError("a hidden window");
    }
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    return window;
}

}  // namespace snip
