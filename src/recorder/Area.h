#pragma once

#include <algorithm>
#include <cstdint>

namespace snip::recorder {

// Part of a recorded picture, in its own pixels. snip::Rect is for places on the screen. The
// right and bottom edges are the first pixels outside it.
struct Area {
    std::uint32_t left = 0;
    std::uint32_t top = 0;
    std::uint32_t right = 0;
    std::uint32_t bottom = 0;

    [[nodiscard]] constexpr std::uint32_t width() const noexcept { return right - left; }
    [[nodiscard]] constexpr std::uint32_t height() const noexcept { return bottom - top; }
    [[nodiscard]] constexpr bool empty() const noexcept { return left >= right || top >= bottom; }

    friend bool operator==(const Area&, const Area&) = default;
};

// The part that both have, which can be empty.
[[nodiscard]] constexpr Area overlap(const Area& a, const Area& b) noexcept {
    return {.left = std::max(a.left, b.left),
            .top = std::max(a.top, b.top),
            .right = std::min(a.right, b.right),
            .bottom = std::min(a.bottom, b.bottom)};
}

// The smallest area that holds both.
[[nodiscard]] constexpr Area around(const Area& a, const Area& b) noexcept {
    if (a.empty() || b.empty()) {
        return a.empty() ? b : a;
    }
    return {.left = std::min(a.left, b.left),
            .top = std::min(a.top, b.top),
            .right = std::max(a.right, b.right),
            .bottom = std::max(a.bottom, b.bottom)};
}

}  // namespace snip::recorder
