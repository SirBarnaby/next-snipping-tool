#pragma once

#include "core/Rect.h"
#include "win/ClickThrough.h"
#include "win/HiddenWindow.h"

#include <windows.h>

namespace snip {

// A window of which nothing is to be seen, and which the mouse goes through. Windows' own windows come up in the middle of
// their owner and above it, so this is one for what has no window of its own, or only one that is always on top.
// `self` is what windowProcOf() finds. The caller shows the window and destroys it, on the same thread.
[[nodiscard]] inline HWND makeClearWindow(const wchar_t* className, const wchar_t* title, WNDPROC handler, void* self, const Rect& place, bool isOnTop) {
    WNDCLASSW description{};
    description.lpfnWndProc = handler;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = className;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    HWND const window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | (isOnTop ? WS_EX_TOPMOST : 0), className, title, WS_POPUP, place.left,
                                        place.top, place.width(), place.height(), nullptr, nullptr, description.hInstance, nullptr);
    if (!window) {
        throwLastError("a clear window");
    }
    letMouseThrough(window, true);
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    return window;
}

}  // namespace snip
