#pragma once

#include <windows.h>

namespace snip {

// Whether the mouse means this window there. Not if another one lies over it, or if it is cut off there, clear or
// lets the mouse through.
[[nodiscard]] inline bool isInFrontAt(HWND window, POINT at) noexcept { return WindowFromPoint(at) == window; }

// Windows makes presses of the mouse out of those with a finger or a pen, and marks them like this. What it says by
// itself, because a window has moved under the pointer, has no mark.
[[nodiscard]] inline bool isFromTouch(LPARAM extra) noexcept {
    constexpr LPARAM Mark = 0xFF515700;
    constexpr LPARAM Marked = 0xFFFFFF00;
    return (extra & Marked) == Mark;
}

struct PointerPlace {
    POINT at{};
    // It is only where a finger or a pen was last. Windows shows it no more, and tells no window that they have gone.
    bool isLeftBehind = false;
};

[[nodiscard]] inline PointerPlace findPointer() noexcept {
    CURSORINFO info{};
    info.cbSize = sizeof info;
    GetCursorInfo(&info);
    return {.at = info.ptScreenPos, .isLeftBehind = (info.flags & CURSOR_SUPPRESSED) != 0};
}

}  // namespace snip
