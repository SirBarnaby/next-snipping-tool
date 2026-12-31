#pragma once

#include <windows.h>

namespace snip {

// Keeps a window of ours out of every snip and recording: what is behind it is in the picture
// instead. Call it once, before the window is first shown.
//
// The window must have WS_EX_LAYERED, and SetLayeredWindowAttributes comes first. Others lose the
// mark when they are hidden and leave a black area from then on, also when marked again (measured
// on build 19045, see docs/stage0.md).
//
// Throws std::system_error if Windows still refuses after a fifth of a second.
void keepOutOfPictures(HWND window);

// The same for a window whose whole picture comes from the graphics chip. It needs no such style, and
// must never be hidden, only cloaked.
void markOutOfPictures(HWND window);

// Whether Windows really leaves it out. Only then may it cover the screen before the picture
// is taken.
[[nodiscard]] bool isOutOfPictures(HWND window) noexcept;

}  // namespace snip
