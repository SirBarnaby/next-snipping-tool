#include "core/PinShape.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace snip {

namespace {

constexpr double Step = 1.1;
constexpr int SmallestSide = 24;
constexpr int LongestSide = 16000;
constexpr double MostPixels = 33e6;  // as many as an 8K screen has
constexpr int FadeStep = 10;
constexpr int StaysOn = 32;  // pixels in each direction

int whole(double value) noexcept {
    return static_cast<int>(std::lround(value));
}

}  // namespace

PinShape::PinShape(const Rect& snipped) noexcept
    : left_(snipped.left), top_(snipped.top), width_(snipped.width()), height_(snipped.height()) {}

double PinShape::zoom() const noexcept {
    return std::pow(Step, level_);
}

Rect PinShape::area() const noexcept {
    const int left = whole(left_);
    const int top = whole(top_);
    return {left, top, left + std::max(1, whole(width_ * zoom())), top + std::max(1, whole(height_ * zoom()))};
}

void PinShape::moveTo(Point corner) noexcept {
    left_ = corner.x;
    top_ = corner.y;
    before_.reset();
}

void PinShape::moveBy(int right, int down) noexcept {
    shift(right, down);
    before_.reset();
}

void PinShape::shift(int right, int down) noexcept {
    left_ += right;
    top_ += down;
}

bool PinShape::fits(int level) const noexcept {
    const double zoom = std::pow(Step, level);
    const double width = width_ * zoom;
    const double height = height_ * zoom;
    // A thin snip may get as thin as it likes, as long as its long side can still be seen.
    return level == 0 || (level < 0 ? std::max(width, height) >= SmallestSide
                                    : std::max(width, height) <= LongestSide && width * height <= MostPixels);
}

void PinShape::zoomBy(int steps, Point at) noexcept {
    const double before = zoom();
    for (; steps != 0; steps += steps > 0 ? -1 : 1) {
        const int next = level_ + (steps > 0 ? 1 : -1);
        if (!fits(next)) {
            break;
        }
        level_ = next;
    }
    const double ratio = zoom() / before;
    left_ = at.x - (at.x - left_) * ratio;
    top_ = at.y - (at.y - top_) * ratio;
    before_.reset();
}

void PinShape::toRealSize(Point at) noexcept {
    zoomBy(-level_, at);
}

void PinShape::fadeBy(int steps) noexcept {
    opacity_ = std::clamp(opacity_ + steps * FadeStep, LeastOpacity, 100);
}

void PinShape::resize(int width, int height) noexcept {
    width_ = width;
    height_ = height;
    while (!fits(level_)) {
        level_ += level_ > 0 ? -1 : 1;
    }
}

void PinShape::keepOn(std::span<const Rect> screens) noexcept {
    const Rect now = area();
    const int across = std::min(StaysOn, now.width());
    const int along = std::min(StaysOn, now.height());
    std::int64_t least = std::numeric_limits<std::int64_t>::max();
    Point nearest{};
    for (const Rect& screen : screens) {
        // The way back to where enough of it is on this screen
        const auto way = [](int start, int end, int from, int to, int enough) {
            return end < from + enough ? from + enough - end : start > to - enough ? to - enough - start : 0;
        };
        const int right = way(now.left, now.right, screen.left, screen.right, across);
        const int down = way(now.top, now.bottom, screen.top, screen.bottom, along);
        const std::int64_t length = std::int64_t{right} * right + std::int64_t{down} * down;
        if (length < least) {
            least = length;
            nearest = {right, down};
        }
    }
    shift(nearest.x, nearest.y);
}

std::int64_t PinShape::shownOn(std::span<const Rect> screens) const noexcept {
    std::int64_t pixels = 0;
    for (const Rect& screen : screens) {
        const Rect part = area().intersected(screen);
        pixels += std::int64_t{part.width()} * part.height();
    }
    return pixels;
}

void PinShape::bringOnto(const Rect& screen) noexcept {
    const Rect now = area();
    const auto start = [](int from, int length, int first, int last) { return std::max(first, std::min(from, last - length)); };
    shift(start(now.left, now.width(), screen.left, screen.right) - now.left, start(now.top, now.height(), screen.top, screen.bottom) - now.top);
}

void PinShape::follow(std::span<const Rect> before, std::span<const Rect> now) noexcept {
    if (now.empty()) {
        return;  // for a moment, while they are changing
    }
    if (before_) {
        PinShape there = *this;
        there.left_ = before_->left;
        there.top_ = before_->top;
        if (there.shownOn(now) >= before_->shown) {
            *this = there;
            before_.reset();
            return;
        }
    }
    const std::int64_t shown = shownOn(before);
    if (shownOn(now) >= shown) {
        return;  // whoever has put it over an edge finds it there
    }
    if (!before_) {
        before_ = Before{.left = left_, .top = top_, .shown = shown};
    }
    const Rect mine = area();
    const auto distance = [&](const Rect& screen) {
        const auto apart = [](int start, int end, int from, int to) { return std::int64_t{std::max({0, from - end, start - to})}; };
        const std::int64_t across = apart(mine.left, mine.right, screen.left, screen.right);
        const std::int64_t along = apart(mine.top, mine.bottom, screen.top, screen.bottom);
        return across * across + along * along;
    };
    bringOnto(*std::ranges::min_element(now, {}, distance));
}

}  // namespace snip
