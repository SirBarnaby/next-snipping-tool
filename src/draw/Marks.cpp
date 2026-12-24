#include "draw/Marks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <numbers>

namespace snip::draw {

namespace {

constexpr int Ring = 3;            // how far outside colors are looked for
constexpr int LeastSmooth = 12;    // along a side, so that no detail of what is beside it shows either
constexpr double Near = 6;         // the larger, the softer do the sides run together
constexpr int Grain = 9;           // of the pattern, in pixels
constexpr double Strength = 26;    // how much it makes darker or lighter at most, of 255

struct Color {
    std::array<double, 3> parts{};
    double weight = 0;

    void add(const Color& other, double share) {
        for (std::size_t i = 0; i < parts.size(); ++i) {
            parts[i] += other.parts[i] * share;
        }
        weight += other.weight * share;
    }
};

// One color for each place along a side, or none at all if there is nothing outside.
std::vector<Color> sideOf(const Image& picture, std::span<const Rect> all, int length, const std::function<Point(int along, int away)>& place) {
    const Rect whole = picture.whole();
    std::vector<Color> sums(static_cast<std::size_t>(length) + 1);  // of everything before
    for (int along = 0; along < length; ++along) {
        Color here;
        for (int away = 1; away <= Ring; ++away) {
            const Point at = place(along, away);
            if (!whole.contains(at) || std::ranges::any_of(all, [&](const Rect& each) { return each.contains(at); })) {
                continue;
            }
            const auto pixel = picture.row(static_cast<std::uint32_t>(at.y)).subspan(static_cast<std::size_t>(at.x) * Image::BytesPerPixel);
            const double alpha = std::to_integer<int>(pixel[3]) / 255.0;
            here.add({{static_cast<double>(pixel[0]), static_cast<double>(pixel[1]), static_cast<double>(pixel[2])}, 1}, alpha);
        }
        Color& next = sums[static_cast<std::size_t>(along) + 1];
        next = sums[static_cast<std::size_t>(along)];
        next.add(here, 1);
    }
    if (sums.back().weight < 0.5) {
        return {};
    }
    std::vector<Color> side;
    const int reach = std::max(LeastSmooth, length / 6);
    for (int along = 0; along < length; ++along) {
        // As far as it takes to find anything.
        for (int far = reach;; far *= 2) {
            Color mean = sums[static_cast<std::size_t>(std::min(length, along + far + 1))];
            mean.add(sums[static_cast<std::size_t>(std::max(0, along - far))], -1);
            if (mean.weight >= 0.5) {
                for (double& each : mean.parts) {
                    each /= mean.weight;
                }
                mean.weight = 1;
                side.push_back(mean);
                break;
            }
        }
    }
    return side;
}

// From 0 to 1, for one corner of the pattern. Quick, and the same on every PC.
double chanceAt(std::uint64_t chance, int column, int row) noexcept {
    std::uint64_t mixed = chance + 0x9E3779B97F4A7C15ull * (static_cast<std::uint64_t>(row) * 65536 + static_cast<std::uint64_t>(column) + 1);
    mixed = (mixed ^ mixed >> 30) * 0xBF58476D1CE4E5B9ull;
    mixed = (mixed ^ mixed >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((mixed ^ mixed >> 31) >> 32) / 4294967296.0;
}

// The same for each pixel of a place. Its corners are far fewer than its pixels.
class Pattern {
public:
    Pattern(std::uint64_t chance, int width, int height) : columns_(width / Grain + 2) {
        for (int row = 0; row < height / Grain + 2; ++row) {
            for (int column = 0; column < columns_; ++column) {
                corners_.push_back(chanceAt(chance, column, row));
            }
        }
        for (int i = 0; i < Grain; ++i) {
            const double share = static_cast<double>(i) / Grain;
            soft_[static_cast<std::size_t>(i)] = share * share * (3 - 2 * share);
        }
    }
    [[nodiscard]] double at(int x, int y) const noexcept {
        const auto* const upper = &corners_[static_cast<std::size_t>(y / Grain * columns_ + x / Grain)];
        const auto* const lower = upper + columns_;
        const double across = soft_[static_cast<std::size_t>(x % Grain)];
        return std::lerp(std::lerp(upper[0], upper[1], across), std::lerp(lower[0], lower[1], across), soft_[static_cast<std::size_t>(y % Grain)]);
    }

private:
    int columns_;
    std::vector<double> corners_;
    std::array<double, Grain> soft_{};
};

}  // namespace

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

Image blurred(const Image& picture, const Blur& blur, std::span<const Rect> all) {
    const Rect& area = blur.area;
    const auto left = sideOf(picture, all, area.height(), [&](int along, int away) { return Point{area.left - away, area.top + along}; });
    const auto right = sideOf(picture, all, area.height(), [&](int along, int away) { return Point{area.right - 1 + away, area.top + along}; });
    const auto top = sideOf(picture, all, area.width(), [&](int along, int away) { return Point{area.left + along, area.top - away}; });
    const auto bottom = sideOf(picture, all, area.width(), [&](int along, int away) { return Point{area.left + along, area.bottom - 1 + away}; });

    Color around;
    for (const auto* const side : {&left, &right, &top, &bottom}) {
        for (const Color& each : *side) {
            around.add(each, 1);
        }
    }
    constexpr double Gray = 128;
    const double brightness = around.weight > 0 ? (around.parts[0] + around.parts[1] + around.parts[2]) / 3 / around.weight : Gray;
    const double strength = brightness < Gray ? Strength : -Strength;

    const Pattern pattern(blur.chance, area.width(), area.height());
    Image result(static_cast<std::uint32_t>(area.width()), static_cast<std::uint32_t>(area.height()));
    for (int y = 0; y < area.height(); ++y) {
        const auto target = result.row(static_cast<std::uint32_t>(y));
        for (int x = 0; x < area.width(); ++x) {
            Color color;
            const auto mix = [&color](const std::vector<Color>& side, int along, int away) {
                if (!side.empty()) {
                    color.add(side[static_cast<std::size_t>(along)], 1 / (away + Near));
                }
            };
            mix(left, y, x);
            mix(right, y, area.width() - 1 - x);
            mix(top, x, y);
            mix(bottom, x, area.height() - 1 - y);
            const double lighter = strength * pattern.at(x, y);
            const auto pixel = target.subspan(static_cast<std::size_t>(x) * Image::BytesPerPixel, Image::BytesPerPixel);
            for (std::size_t i = 0; i < color.parts.size(); ++i) {
                const double part = color.weight > 0 ? color.parts[i] / color.weight : Gray;
                pixel[i] = static_cast<std::byte>(std::lround(std::clamp(part + lighter, 0.0, 255.0)));
            }
            pixel[3] = std::byte{0xFF};
        }
    }
    return result;
}

}  // namespace snip::draw
