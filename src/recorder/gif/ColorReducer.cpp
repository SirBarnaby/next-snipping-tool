#include "recorder/gif/ColorReducer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>

namespace snip::recorder::gif {
namespace {

constexpr std::size_t AxisCount = 3;

// A place in color space, stretched so that plain distance matches difference().
using Place = std::array<float, AxisCount>;

const Place AxisScale = {std::sqrt(static_cast<float>(RedWeight)),
                         std::sqrt(static_cast<float>(GreenWeight)),
                         std::sqrt(static_cast<float>(BlueWeight))};

struct Point {
    Place at{};
    float weight = 0;
};

Place placeOf(Rgb color) {
    return {static_cast<float>(redOf(color)) * AxisScale[0],
            static_cast<float>(greenOf(color)) * AxisScale[1],
            static_cast<float>(blueOf(color)) * AxisScale[2]};
}

Rgb colorAt(const Place& place) {
    const auto channel = [&](std::size_t axis) {
        return std::clamp(static_cast<int>(std::lround(place[axis] / AxisScale[axis])), 0, 255);
    };
    return makeRgb(channel(0), channel(1), channel(2));
}

void addWeighted(Point& sum, const Place& at, float weight) {
    for (std::size_t axis = 0; axis < AxisCount; ++axis) {
        sum.at[axis] += at[axis] * weight;
    }
    sum.weight += weight;
}

Place middleOf(const Point& sum) {
    return {sum.at[0] / sum.weight, sum.at[1] / sum.weight, sum.at[2] / sum.weight};
}

// Photos have too many colors to handle one by one, so those that share their upper bits
// are joined first.
std::vector<Point> joinCloseColors(std::span<const ColorCounter::Entry> colors) {
    constexpr int KeptBits = 5;
    constexpr int DroppedBits = 8 - KeptBits;
    std::vector<Point> cells(std::size_t{1} << (AxisCount * KeptBits));
    for (const auto& [color, count] : colors) {
        const int cell = ((redOf(color) >> DroppedBits) << (2 * KeptBits)) |
                         ((greenOf(color) >> DroppedBits) << KeptBits) |
                         (blueOf(color) >> DroppedBits);
        addWeighted(cells[static_cast<std::size_t>(cell)], placeOf(color),
                    static_cast<float>(count));
    }
    std::erase_if(cells, [](const Point& cell) { return cell.weight == 0; });
    for (Point& cell : cells) {
        cell.at = middleOf(cell);
    }
    return cells;
}

std::vector<Point> pointsOf(std::span<const ColorCounter::Entry> colors) {
    std::vector<Point> points;
    points.reserve(colors.size());
    std::ranges::transform(colors, std::back_inserter(points), [](const ColorCounter::Entry& entry) {
        return Point{.at = placeOf(entry.color), .weight = static_cast<float>(entry.count)};
    });
    return points;
}

// Points that will share one color, and what that costs.
struct Group {
    std::span<Point> points;
    Place middle{};
    double error = 0;
    std::size_t widestAxis = 0;
};

Group makeGroup(std::span<Point> points) {
    std::array<double, AxisCount> sum{};
    std::array<double, AxisCount> squares{};
    double weight = 0;
    for (const Point& point : points) {
        weight += point.weight;
        for (std::size_t axis = 0; axis < AxisCount; ++axis) {
            const double value = point.at[axis];
            sum[axis] += value * point.weight;
            squares[axis] += value * value * point.weight;
        }
    }
    Group group{.points = points};
    std::array<double, AxisCount> spread{};
    for (std::size_t axis = 0; axis < AxisCount; ++axis) {
        group.middle[axis] = static_cast<float>(sum[axis] / weight);
        // A single point can come out a hair below zero.
        spread[axis] = std::max(0.0, squares[axis] - sum[axis] * sum[axis] / weight);
        group.error += spread[axis];
    }
    group.widestAxis =
        static_cast<std::size_t>(std::distance(spread.begin(), std::ranges::max_element(spread)));
    if (points.size() == 1) {
        group.error = 0;
    }
    return group;
}

// Where to cut points sorted along an axis so that the two parts cost least.
std::size_t bestCut(std::span<const Point> sorted, std::size_t axis) {
    double sum = 0;
    double weight = 0;
    for (const Point& point : sorted) {
        sum += static_cast<double>(point.at[axis]) * point.weight;
        weight += point.weight;
    }
    double leftSum = 0;
    double leftWeight = 0;
    double bestGain = -1;
    std::size_t best = 1;
    for (std::size_t i = 0; i + 1 < sorted.size(); ++i) {
        leftSum += static_cast<double>(sorted[i].at[axis]) * sorted[i].weight;
        leftWeight += sorted[i].weight;
        const double rightSum = sum - leftSum;
        const double gain =
            leftSum * leftSum / leftWeight + rightSum * rightSum / (weight - leftWeight);
        if (gain > bestGain) {
            bestGain = gain;
            best = i + 1;
        }
    }
    return best;
}

// Cuts the costliest group in two until there are enough groups.
std::vector<Place> splitIntoGroups(std::span<Point> points, std::size_t count) {
    std::vector<Group> groups{makeGroup(points)};
    while (groups.size() < count) {
        Group& costliest = *std::ranges::max_element(groups, {}, &Group::error);
        if (costliest.error <= 0) {
            break;
        }
        const Group group = costliest;
        const std::size_t axis = group.widestAxis;
        std::ranges::sort(group.points, {}, [axis](const Point& point) { return point.at[axis]; });
        const std::size_t cut = bestCut(group.points, axis);
        costliest = makeGroup(group.points.first(cut));
        groups.push_back(makeGroup(group.points.subspan(cut)));
    }
    std::vector<Place> middles;
    middles.reserve(groups.size());
    std::ranges::transform(groups, std::back_inserter(middles), &Group::middle);
    return middles;
}

std::size_t closest(std::span<const Place> places, const Place& at) {
    float shortest = std::numeric_limits<float>::max();
    std::size_t best = 0;
    for (std::size_t i = 0; i < places.size(); ++i) {
        const float red = places[i][0] - at[0];
        const float green = places[i][1] - at[1];
        const float blue = places[i][2] - at[2];
        if (const float distance = red * red + green * green + blue * blue; distance < shortest) {
            shortest = distance;
            best = i;
        }
    }
    return best;
}

// Moves every place after the first `fixed` to the middle of the points nearest to it.
void settle(std::vector<Place>& places, std::size_t fixed, std::span<const Point> points) {
    constexpr int Rounds = 2;
    for (int round = 0; round < Rounds; ++round) {
        std::vector<Point> sums(places.size());
        for (const Point& point : points) {
            addWeighted(sums[closest(places, point.at)], point.at, point.weight);
        }
        for (std::size_t i = fixed; i < places.size(); ++i) {
            if (sums[i].weight > 0) {
                places[i] = middleOf(sums[i]);
            }
        }
    }
}

}  // namespace

std::vector<Rgb> reduceColors(std::span<const ColorCounter::Entry> colors, std::size_t most, Care care) {
    // A flat background must keep its exact color, or every patch drawn on it later would
    // stand out. Anything with at least twice its fair share counts as one.
    std::uint64_t pixels = 0;
    for (const auto& entry : colors) {
        pixels += entry.count;
    }
    std::vector<Rgb> kept;
    std::vector<ColorCounter::Entry> others;
    others.reserve(colors.size());
    for (const auto& entry : colors) {
        if (std::uint64_t{entry.count} * most > pixels * 2) {
            kept.push_back(entry.color);
        } else {
            others.push_back(entry);
        }
    }

    std::vector<Point> points = care == Care::Quick ? joinCloseColors(others) : pointsOf(others);
    std::vector<Place> places;
    std::ranges::transform(kept, std::back_inserter(places), placeOf);
    std::ranges::copy(splitIntoGroups(points, most - kept.size()), std::back_inserter(places));
    settle(places, kept.size(), points);

    std::vector<Rgb> result = kept;
    std::ranges::transform(std::span(places).subspan(kept.size()), std::back_inserter(result),
                           colorAt);
    std::ranges::sort(result);
    const auto repeats = std::ranges::unique(result);
    result.erase(repeats.begin(), repeats.end());
    return result;
}

}  // namespace snip::recorder::gif
