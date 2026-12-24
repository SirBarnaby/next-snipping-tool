#include "draw/Marks.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>

namespace snip::draw {

std::vector<Spot> arrowLine(Point from, Point to, double width) {
    const double across = to.x - from.x;
    const double down = to.y - from.y;
    const double length = std::hypot(across, down);
    if (length < 1) {
        return {};
    }
    const double head = std::min(std::max(12.0, 5 * width), length * 0.6);
    constexpr double Angle = std::numbers::pi / 6;
    const double back = std::atan2(-down, -across);
    const auto side = [&](double turn) {
        return Spot{static_cast<float>(to.x + head * std::cos(back + turn)), static_cast<float>(to.y + head * std::sin(back + turn))};
    };
    const Spot start{static_cast<float>(from.x), static_cast<float>(from.y)};
    const Spot tip{static_cast<float>(to.x), static_cast<float>(to.y)};
    return {start, tip, side(Angle), tip, side(-Angle)};
}

std::vector<Spot> boxLine(Point from, Point to) {
    if (from.x == to.x || from.y == to.y) {
        return {};
    }
    const auto spot = [](int x, int y) { return Spot{static_cast<float>(x), static_cast<float>(y)}; };
    return {spot(from.x, from.y), spot(to.x, from.y), spot(to.x, to.y), spot(from.x, to.y), spot(from.x, from.y)};
}

Point evenArrow(Point from, Point to) noexcept {
    const double across = to.x - from.x;
    const double down = to.y - from.y;
    constexpr double Eighth = std::numbers::pi / 4;
    const double angle = std::round(std::atan2(down, across) / Eighth) * Eighth;
    const double length = across * std::cos(angle) + down * std::sin(angle);
    return {from.x + static_cast<int>(std::lround(length * std::cos(angle))), from.y + static_cast<int>(std::lround(length * std::sin(angle)))};
}

Point evenBox(Point from, Point to) noexcept {
    const int side = std::max(std::abs(to.x - from.x), std::abs(to.y - from.y));
    return {from.x + (to.x < from.x ? -side : side), from.y + (to.y < from.y ? -side : side)};
}

}  // namespace snip::draw
