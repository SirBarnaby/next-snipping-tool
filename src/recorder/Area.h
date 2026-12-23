#pragma once

#include "core/Rect.h"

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

struct Extent {
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    friend bool operator==(const Extent&, const Extent&) = default;
};

// For what is shared with the rest of the app.
[[nodiscard]] constexpr Rect asRect(const Area& area) noexcept {
    return {static_cast<std::int32_t>(area.left), static_cast<std::int32_t>(area.top),
            static_cast<std::int32_t>(area.right), static_cast<std::int32_t>(area.bottom)};
}
// The rect must not begin outside the picture.
[[nodiscard]] constexpr Area asArea(const Rect& rect) noexcept {
    return {static_cast<std::uint32_t>(rect.left), static_cast<std::uint32_t>(rect.top),
            static_cast<std::uint32_t>(rect.right), static_cast<std::uint32_t>(rect.bottom)};
}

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
