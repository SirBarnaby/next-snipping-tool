#pragma once

#include "core/Rect.h"
#include "win/Handle.h"

#include <windows.h>

#include <chrono>

namespace snip::ui {

// A window for nothing but what graphics::Composition puts into it. It stands in for one of ours while that is to
// move or fade as only the graphics chip can do it: it lies right over it with the same picture, which then moves,
// and the other one goes out of sight. It is never active, has no place in Alt+Tab and is in no snip. Clicks go to a
// window of the same thread below it, and to anyone's after letMouseThrough(). `unseen` for tests: it never reaches the
// screen.
[[nodiscard]] Owned<HWND, DestroyWindow> makePictureWindow(const Rect& place, bool unseen);

// The window right above another one, or HWND_TOPMOST if there is none that anything can be put behind.
[[nodiscard]] HWND above(HWND window) noexcept;
void putBehind(HWND picture, HWND other) noexcept;
// What lies over that window lies over its picture too then.
void putRightAbove(HWND picture, HWND window) noexcept;

inline constexpr int UntilSeen = 2;  // redraws until what was shown is on the screen for certain
// Somebody has pressed already, and then it goes without rather than late.
inline constexpr std::chrono::milliseconds LongestWaitForChip{100};

}  // namespace snip::ui
