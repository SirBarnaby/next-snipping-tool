#pragma once

#include <windows.h>

namespace snip {

// Whether the mouse means this window there. Not if another one lies over it, or if it is cut off there, clear or
// lets the mouse through.
[[nodiscard]] inline bool isInFrontAt(HWND window, POINT at) noexcept { return WindowFromPoint(at) == window; }

// The same for where the mouse is. After a finger or a pen it isn't anywhere: Windows leaves the pointer where they
// were and shows it no more.
[[nodiscard]] inline bool isPointerOn(HWND window) noexcept {
    CURSORINFO pointer{};
    pointer.cbSize = sizeof pointer;
    return GetCursorInfo(&pointer) && (pointer.flags & CURSOR_SUPPRESSED) == 0 && isInFrontAt(window, pointer.ptScreenPos);
}

}  // namespace snip
