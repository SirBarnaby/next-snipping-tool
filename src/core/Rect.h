#pragma once

#include <algorithm>
#include <cstdint>

namespace snip {

struct Point {
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(const Point&, const Point&) = default;
};

// An area in real screen pixels, on the desktop that spans all screens, so
// coordinates can be negative. Right and bottom lie just outside the area.
struct Rect {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    // The area between two corners, given in any order.
    [[nodiscard]] static constexpr Rect between(Point a, Point b) noexcept {
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
    }

    [[nodiscard]] constexpr std::int32_t width() const noexcept { return right - left; }
    [[nodiscard]] constexpr std::int32_t height() const noexcept { return bottom - top; }
    [[nodiscard]] constexpr bool empty() const noexcept { return right <= left || bottom <= top; }

    [[nodiscard]] constexpr bool contains(Point p) const noexcept {
        return p.x >= left && p.x < right && p.y >= top && p.y < bottom;
    }

    // The part both areas cover, or an empty Rect.
    [[nodiscard]] constexpr Rect intersected(const Rect& other) const noexcept {
        const Rect both{std::max(left, other.left), std::max(top, other.top), std::min(right, other.right),
                        std::min(bottom, other.bottom)};
        return both.empty() ? Rect{} : both;
    }

    [[nodiscard]] constexpr Rect moved(std::int32_t x, std::int32_t y) const noexcept {
        return {left + x, top + y, right + x, bottom + y};
    }

    [[nodiscard]] constexpr Rect grown(std::int32_t by) const noexcept {  // to every side
        return {left - by, top - by, right + by, bottom + by};
    }

    // The smallest area that holds both.
    [[nodiscard]] constexpr Rect united(const Rect& other) const noexcept {
        if (empty() || other.empty()) {
            return empty() ? other : *this;
        }
        return {std::min(left, other.left), std::min(top, other.top), std::max(right, other.right),
                std::max(bottom, other.bottom)};
    }

    friend bool operator==(const Rect&, const Rect&) = default;
};

}  // namespace snip
