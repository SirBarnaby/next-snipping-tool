#include "recorder/gif/Picture.h"

#include <algorithm>
#include <cstring>
#include <ranges>

namespace snip::recorder::gif {

Picture::Picture(std::uint32_t width, std::uint32_t height)
    : width_(width), height_(height), colors_(std::size_t{width} * height, NothingYet) {}

Picture::Picture(const Image& image)
    : width_(image.width()), height_(image.height()), colors_(std::size_t{width_} * height_) {
    constexpr Rgb ColorBits = 0x00FFFFFF;
    std::memcpy(colors_.data(), image.pixels().data(), image.pixels().size());
    for (Rgb& color : colors_) {
        color &= ColorBits;
    }
}

Area changedArea(const Picture& before, const Picture& now) {
    Area area{now.width(), now.height(), 0, 0};
    for (std::uint32_t y = 0; y < now.height(); ++y) {
        const auto oldRow = before.row(y);
        const auto newRow = now.row(y);
        const auto first = std::ranges::mismatch(newRow, oldRow).in1;
        if (first == newRow.end()) {
            continue;
        }
        const auto last =
            std::ranges::mismatch(newRow | std::views::reverse, oldRow | std::views::reverse).in1;
        area.left = std::min(area.left, static_cast<std::uint32_t>(first - newRow.begin()));
        area.right = std::max(area.right, static_cast<std::uint32_t>(last.base() - newRow.begin()));
        area.top = std::min(area.top, y);
        area.bottom = y + 1;
    }
    return area;
}

}  // namespace snip::recorder::gif
