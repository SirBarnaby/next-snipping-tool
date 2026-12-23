#include "core/Panel.h"

#include <algorithm>
#include <cstring>

namespace snip {

void colorsAround(const Image& picture, Point at, int side, std::span<std::uint32_t> colors) {
    const int half = side / 2;
    const int lastX = static_cast<int>(picture.width()) - 1;
    const int lastY = static_cast<int>(picture.height()) - 1;
    std::size_t i = 0;
    for (int y = at.y - half; y <= at.y + half; ++y) {
        const auto row = picture.row(static_cast<std::uint32_t>(std::clamp(y, 0, lastY)));
        for (int x = at.x - half; x <= at.x + half && i < colors.size(); ++x, ++i) {
            std::memcpy(&colors[i], row.data() + std::clamp(x, 0, lastX) * 4, sizeof(std::uint32_t));
            colors[i] &= 0x00FFFFFF;
        }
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
