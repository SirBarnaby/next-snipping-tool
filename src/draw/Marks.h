#pragma once

#include "core/Blur.h"
#include "core/Rect.h"

#include <cstdint>
#include <string>
#include <vector>

// What can be put on a snip besides lines drawn by hand. All places are in pixels of the snip.
namespace snip::draw {

// Written words. They break at the right edge of the snip.
struct Words {
    Point at;  // the upper left corner
    std::wstring text;
    std::uint32_t color = 0;  // 0xRRGGBB
    int size = 0;             // of the font

    friend bool operator==(const Words&, const Words&) = default;
};

struct Spot {
    float x = 0;
    float y = 0;
};
// The points that a pen goes through for these.
[[nodiscard]] std::vector<Spot> arrowLine(Point from, Point to, double width);
[[nodiscard]] std::vector<Spot> boxLine(Point from, Point to);
// With Shift: an arrow in one of eight directions, and a box with equal sides.
[[nodiscard]] Point evenArrow(Point from, Point to) noexcept;
[[nodiscard]] Point evenBox(Point from, Point to) noexcept;

}  // namespace snip::draw
