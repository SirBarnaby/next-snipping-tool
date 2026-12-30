#pragma once

#include "core/Rect.h"
#include "theme/Look.h"

#include <array>

namespace snip::look {

// Lines are in the accent color with a thin edge beside them, because no color can be seen on
// every background. White goes with most accents, black with light ones.
[[nodiscard]] Color edgeBeside(Color accent) noexcept;

// How well two colors can be told apart, from 1 (the same) to 21, as WCAG measures it.
[[nodiscard]] double contrast(Color a, Color b) noexcept;

// Windows' own lighter and darker shades of the accent color, the nearest first.
struct AccentShades {
    std::array<Color, 3> lighter{rgb(0x429CE3), rgb(0x76B9ED), rgb(0xA6D8FF)};
    std::array<Color, 3> darker{rgb(0x005A9E), rgb(0x004275), rgb(0x002642)};

    friend bool operator==(const AccentShades&, const AccentShades&) = default;
};
// The accent color where it can be read beside this one, and otherwise the first of its shades that can.
[[nodiscard]] Color readable(Color accent, const AccentShades& shades, Color beside) noexcept;

// A line around an area with its edge outside it. Both lie outside the area, so they are never
// in a snip of it. No two parts overlap. `width` is that of the line.
struct Outline {
    std::array<Rect, 4> line;
    std::array<Rect, 4> edge;
};
[[nodiscard]] Outline outlineAround(const Rect& area, int width) noexcept;

// For where the screen isn't dimmed, as around a recording or a pin. One edge isn't enough
// there, so the line has white on one side and black on the other. On any background one of the
// two has a contrast of at least 4.5.
struct DoubleOutline {
    static constexpr Color InnerColor = rgb(0xFFFFFF);
    static constexpr Color OuterColor = rgb(0x000000);
    // All three together, for a line of that width, and the other way around.
    [[nodiscard]] static constexpr int wholeWidth(int line) noexcept { return line + 2 * EdgeWidth; }
    [[nodiscard]] static constexpr int lineIn(int wholeWidth) noexcept { return wholeWidth - 2 * EdgeWidth; }
    std::array<Rect, 4> inner;  // next to the area
    std::array<Rect, 4> line;   // in the accent color
    std::array<Rect, 4> outer;

    friend bool operator==(const DoubleOutline&, const DoubleOutline&) = default;
};
[[nodiscard]] DoubleOutline doubleOutlineAround(const Rect& area, int width) noexcept;

}  // namespace snip::look
