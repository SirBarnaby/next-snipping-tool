#pragma once

#include "core/Rect.h"

#include <array>
#include <cstdint>

namespace snip::look {

// The edge that Windows' own tool draws around an area: a white line of one pixel at every scaling, and a
// soft white glow on both sides of it. It has no accent color, and light, dark and high contrast change
// nothing about it. The line lies on the first pixels of the area at the left and the top, and on the first
// ones beyond it at the right and the bottom.
struct WindowsEdge {
    static constexpr int Outside = 5;  // how far the glow reaches
    static constexpr int Inside = 7;
    static constexpr int Side = Outside + 1 + Inside;
    // How much white lies on each pixel around the upper left corner, row by row. The line is in row and
    // column `Outside`. In the last ones the corner is over, and they are what the sides look like.
    std::array<std::array<std::uint8_t, Side>, Side> corner;
};
[[nodiscard]] WindowsEdge windowsEdge(int percent);

// Where its parts go: the four corners and the four sides between them. In a small area they would lie
// over each other, so each has its half of it.
struct EdgePart {
    Rect place;
    Rect shown;  // the part of that place that counts. Empty if there is no room for it
    bool isRight = false;   // the corner is mirrored for these
    bool isBottom = false;
};
[[nodiscard]] std::array<EdgePart, 8> windowsEdgeAround(const Rect& area) noexcept;

}  // namespace snip::look
