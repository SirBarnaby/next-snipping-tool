#pragma once

#include "core/Image.h"
#include "core/Rect.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace snip {

// The colors around a place in a picture, row by row and as 0xRRGGBB, for a magnifier with
// `side` pixels in each direction. Beyond the edge there is nothing, which is black.
void colorsAround(const Image& picture, Point at, int side, std::span<std::uint32_t> colors);

// Where the panel stands so that it doesn't cover the pointer: to the lower right of it, and on
// another side where there is no room.
[[nodiscard]] Rect placePanel(const Rect& screen, Point pointer, int width, int height, Point away) noexcept;
// Fixed in the upper right corner, and in the left one while the pointer is there.
[[nodiscard]] Rect placePanelInCorner(const Rect& screen, Point pointer, int width, int height, int fromEdge) noexcept;

}  // namespace snip
