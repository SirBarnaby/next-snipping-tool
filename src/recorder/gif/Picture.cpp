#include "recorder/gif/Picture.h"

#include <algorithm>
#include <cstddef>
#include <ranges>

namespace snip::recorder::gif {

Picture::Picture(std::uint32_t width, std::uint32_t height)
    : width_(width), height_(height), colors_(std::size_t{width} * height, NothingYet) {}

void Picture::copy(const Image& image) noexcept {
    const std::byte* pixel = image.pixels().data();
    for (Rgb& color : colors_) {
        color = loadColor(pixel);
        pixel += Image::BytesPerPixel;
    }
}

Area changedArea(const Picture& before, const Picture& now) {
    Area area{now.width(), now.height(), 0, 0};
    for (std::uint32_t y = 0; y < now.height(); ++y) {
        const auto oldRow = before.row(y);
        const auto newRow = now.row(y);
        if (std::ranges::equal(newRow, oldRow)) {  // much quicker than looking for the first
            continue;
        }
        const auto first = std::ranges::mismatch(newRow, oldRow).in1;
        const auto last =
            std::ranges::mismatch(newRow | std::views::reverse, oldRow | std::views::reverse).in1;
        area.left = std::min(area.left, static_cast<std::uint32_t>(first - newRow.begin()));
        area.right = std::max(area.right, static_cast<std::uint32_t>(last.base() - newRow.begin()));
        area.top = std::min(area.top, y);
        area.bottom = y + 1;
    }
    return area;
}

void countNewColors(const Picture& before, const Picture& now, const Area& area,
                    ColorCounter& counter) {
    counter.clear();
    for (std::uint32_t y = area.top; y < area.bottom; ++y) {
        const auto oldRow = before.row(y);
        const auto newRow = now.row(y);
        for (std::uint32_t x = area.left; x < area.right; ++x) {
            if (newRow[x] != oldRow[x]) {
                counter.add(newRow[x]);
            }
        }
    }
}

}  // namespace snip::recorder::gif
