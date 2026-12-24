#pragma once

#include "core/Rect.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace snip::look {

// The edge that Windows' own tool draws around an area: a white line and a soft white glow on both sides of
// it. It has no accent color, and light, dark and high contrast change nothing about it. The line is one
// pixel wide, two from 200% on and three from 300%. It begins on the first pixel of the area at the left and
// the top, and ends on the first one beyond it at the right and the bottom.
struct WindowsEdge {
    int outside = 0;  // how far it reaches from the first pixel of the line
    int inside = 0;
    // How much white lies on each pixel around the upper left corner, row by row. The line begins in row and
    // column `outside`. In the last ones the corner is over, and they are what the sides look like.
    std::vector<std::uint8_t> corner;

    [[nodiscard]] int side() const noexcept { return outside + 1 + inside; }
    [[nodiscard]] std::uint8_t at(int row, int column) const { return corner[static_cast<std::size_t>(row * side() + column)]; }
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
[[nodiscard]] std::array<EdgePart, 8> windowsEdgeAround(const Rect& area, const WindowsEdge& edge) noexcept;

}  // namespace snip::look
