#include "core/Panel.h"

#include <algorithm>
#include <cstring>

namespace snip {

void colorsAround(const Image& picture, Point at, int side, std::span<std::uint32_t> colors) {
    const Rect whole{0, 0, static_cast<int>(picture.width()), static_cast<int>(picture.height())};
    for (int i = 0; i < side * side; ++i) {
        const Point place{at.x + i % side - side / 2, at.y + i / side - side / 2};
        std::uint32_t color = 0;
        if (whole.contains(place)) {
            const auto row = picture.row(static_cast<std::uint32_t>(place.y));
            std::memcpy(&color, row.data() + static_cast<std::size_t>(place.x) * Image::BytesPerPixel, sizeof color);
        }
        colors[static_cast<std::size_t>(i)] = color & 0xFFFFFF;
    }
}

Rect placePanel(const Rect& screen, Point pointer, int width, int height, int away) noexcept {
    int x = pointer.x + away;
    int y = pointer.y + away;
    if (x + width > screen.right) {
        x = pointer.x - away - width;
    }
    if (y + height > screen.bottom) {
        y = pointer.y - away - height;
    }
    // On a very small screen it can't have both, and then it must at least be on it.
    x = std::max(x, screen.left);
    y = std::max(y, screen.top);
    return {x, y, x + width, y + height};
}

Rect placePanelInCorner(const Rect& screen, Point pointer, int width, int height, int fromEdge) noexcept {
    const Rect right{screen.right - fromEdge - width, screen.top + fromEdge, screen.right - fromEdge,
                     screen.top + fromEdge + height};
    // Before the pointer gets there, not after.
    const Rect near{right.left - 2 * fromEdge, screen.top, screen.right, right.bottom + 2 * fromEdge};
    return near.contains(pointer) ? right.moved(screen.left + fromEdge - right.left, 0) : right;
}

}  // namespace snip
