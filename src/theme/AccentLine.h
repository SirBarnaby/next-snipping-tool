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

// A line around an area with its edge outside it. Both lie outside the area, so they are never
// in a snip of it. No two parts overlap.
struct Outline {
    std::array<Rect, 4> line;
    std::array<Rect, 4> edge;
};
[[nodiscard]] Outline outlineAround(const Rect& area, int width) noexcept;

}  // namespace snip::look
