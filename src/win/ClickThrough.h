#pragma once

#include <windows.h>

namespace snip {

// Whether the mouse goes on to whatever lies behind a window, as if it weren't there. Between programs Windows does
// that only for windows with both of these styles.
inline void letMouseThrough(HWND window, bool isThrough) noexcept {
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (((style & WS_EX_TRANSPARENT) != 0) == isThrough) {
        return;
    }
    // One for graphics::Composition has the second style only meanwhile. The others that need this have it for good.
    const bool isBare = (style & WS_EX_NOREDIRECTIONBITMAP) != 0;
    const LONG_PTR both = WS_EX_TRANSPARENT | (isBare ? WS_EX_LAYERED : 0);
    SetWindowLongPtrW(window, GWL_EXSTYLE, isThrough ? style | both : style & ~both);
    if (isThrough && isBare) {
        SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);  // Windows promises to show a layered one only after that
    }
}

}  // namespace snip
