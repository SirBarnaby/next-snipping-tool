#include "recorder/Mask.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace snip::recorder {
namespace {

// The square of how far a point is from the line between two others.
double squaredDistance(Mask::Point point, Mask::Point from, Mask::Point to) {
    const double lineX = to.x - from.x;
    const double lineY = to.y - from.y;
    const double length = lineX * lineX + lineY * lineY;
    const double along =
        length == 0 ? 0 : ((point.x - from.x) * lineX + (point.y - from.y) * lineY) / length;
    const double part = std::clamp(along, 0.0, 1.0);
    const double x = point.x - (from.x + part * lineX);
    const double y = point.y - (from.y + part * lineY);
    return x * x + y * y;
}

std::uint32_t edge(double place, std::uint32_t limit) {
    return static_cast<std::uint32_t>(std::clamp(place, 0.0, static_cast<double>(limit)));
}

}  // namespace

Mask::Mask(std::uint32_t width, std::uint32_t height)
    : width_(width),
      height_(height),
      painted_(std::size_t{width} * height),
      area_{.left = width, .top = height, .right = 0, .bottom = 0} {}

void Mask::paint(Point from, Point to, double size) {
    const double radius = size / 2;
    const Area around{.left = edge(std::floor(std::min(from.x, to.x) - radius), width_),
                      .top = edge(std::floor(std::min(from.y, to.y) - radius), height_),
                      .right = edge(std::ceil(std::max(from.x, to.x) + radius), width_),
                      .bottom = edge(std::ceil(std::max(from.y, to.y) + radius), height_)};
    area_ = {.left = std::min(area_.left, around.left),
             .top = std::min(area_.top, around.top),
             .right = std::max(area_.right, around.right),
             .bottom = std::max(area_.bottom, around.bottom)};
    for (std::uint32_t y = around.top; y < around.bottom; ++y) {
        for (std::uint32_t x = around.left; x < around.right; ++x) {
            const Point middle{.x = x + 0.5, .y = y + 0.5};
            if (squaredDistance(middle, from, to) <= radius * radius) {
                painted_[std::size_t{y} * width_ + x] = 1;
            }
        }
    }
}

void Mask::fill(const Area& area) {
    area_ = {.left = std::min(area_.left, area.left),
             .top = std::min(area_.top, area.top),
             .right = std::max(area_.right, area.right),
             .bottom = std::max(area_.bottom, area.bottom)};
    for (std::uint32_t y = area.top; y < area.bottom; ++y) {
        const auto row = painted_.begin() + static_cast<std::ptrdiff_t>(std::size_t{y} * width_);
        std::fill(row + area.left, row + area.right, std::uint8_t{1});
    }
}

std::size_t Mask::countIn(const Area& area) const noexcept {
    std::size_t count = 0;
    for (std::uint32_t y = area.top; y < area.bottom; ++y) {
        const auto row = painted_.begin() + static_cast<std::ptrdiff_t>(std::size_t{y} * width_);
        count += static_cast<std::size_t>(std::count(row + area.left, row + area.right, std::uint8_t{1}));
    }
    return count;
}

}  // namespace snip::recorder
