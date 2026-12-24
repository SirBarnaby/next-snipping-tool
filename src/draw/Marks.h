#pragma once

#include "core/Image.h"
#include "core/Rect.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

// What can be put on a snip besides lines drawn by hand. All places are in pixels of the snip.
namespace snip::draw {

// A place that nobody can read any more.
struct Blur {
    Rect area;
    std::uint64_t chance = 0;  // where its pattern comes from, so that it looks the same each time

    friend bool operator==(const Blur&, const Blur&) = default;
};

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

// What the blurred place shows. `area` has to lie in the picture. Nothing that lies there gets into it,
// not even a rough color, since even short words could be worked out from that. Its colors come from a
// thin ring around it and run together. `all` are the places of all blurs on the snip, as what
// lies under another one doesn't count either. A soft pattern shows that something is hidden.
[[nodiscard]] Image blurred(const Image& picture, const Blur& blur, std::span<const Rect> all);

}  // namespace snip::draw
