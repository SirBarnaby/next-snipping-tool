#pragma once

#include "core/Rect.h"

#include <cstdint>

namespace snip {

// How a screen is turned, such as an upright one. Windows names it like this, and hands out pictures
// of the screen as if it weren't.
enum class Turn { None, Quarter, Half, ThreeQuarters };

[[nodiscard]] constexpr bool liesOnItsSide(Turn turn) noexcept { return turn == Turn::Quarter || turn == Turn::ThreeQuarters; }

// Where an area of such a picture is for whoever looks at the screen. The picture has this size before
// it is turned.
[[nodiscard]] constexpr Rect turned(const Rect& area, Turn turn, std::int32_t width, std::int32_t height) noexcept {
    switch (turn) {
        case Turn::Quarter: return {height - area.bottom, area.left, height - area.top, area.right};
        case Turn::Half: return {width - area.right, height - area.bottom, width - area.left, height - area.top};
        case Turn::ThreeQuarters: return {area.top, width - area.right, area.bottom, width - area.left};
        default: return area;
    }
}

}  // namespace snip
