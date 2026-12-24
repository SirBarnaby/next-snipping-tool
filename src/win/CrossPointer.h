#pragma once

#include "core/Image.h"
#include "theme/Look.h"
#include "win/Handle.h"

namespace snip {

// The pointer for choosing an area, in the color of our lines. Windows' own cross turns the colors around
// that it lies on, so on a blue line it is orange. It is as large as that one, also after someone has
// made the pointer larger.
class CrossPointer {
public:
    // For a screen with this scaling, and made only if it isn't there yet. Good until the next one, and
    // Windows' own cross if there is none. Quick enough for each move of the mouse.
    HCURSOR get(look::Color line, unsigned dpi);

private:
    look::Color line_;
    unsigned dpi_ = 0;
    ULONGLONG lookedAt_ = 0;  // at how large Windows' own is, which somebody may change
    int size_ = 0;
    int width_ = 0;
    Owned<HCURSOR, DestroyCursor> made_;
};

// What it looks like in a square of that size: lines as wide as the guide lines, with a white and a black
// edge. It points at the pixel in the middle, crossingIn().
[[nodiscard]] Image crossPicture(int size, int width, look::Color line);
[[nodiscard]] constexpr int crossingIn(int size) noexcept { return size / 2; }

}  // namespace snip
