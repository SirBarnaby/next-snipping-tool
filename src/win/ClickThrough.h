#pragma once

#include <windows.h>

namespace snip {

// Whether the mouse goes on to whatever lies behind a window, as if it weren't there. Between programs Windows does
// that only for windows with both of these styles.
inline void letMouseThrough(HWND window, bool isThrough) noexcept {
    constexpr LONG_PTR Both = WS_EX_TRANSPARENT | WS_EX_LAYERED;
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (((style & Both) != 0) == isThrough) {
        return;
    }
    SetWindowLongPtrW(window, GWL_EXSTYLE, isThrough ? style | Both : style & ~Both);
    if (isThrough) {
        SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);  // a layered window isn't seen before that
    }
}

}  // namespace snip
