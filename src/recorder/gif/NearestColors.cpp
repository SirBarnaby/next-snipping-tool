#include "recorder/gif/NearestColors.h"

#include <algorithm>
#include <limits>

namespace snip::recorder::gif {

NearestColors::NearestColors(std::span<const Rgb> colors)
    : colors_(colors.begin(), colors.end()),
      reds_(reachesAlong(RedWeight, redOf)),
      greens_(reachesAlong(GreenWeight, greenOf)),
      blues_(reachesAlong(BlueWeight, blueOf)),
      cubes_(CubesInARow * CubesInARow * CubesInARow) {}

template <typename ChannelOf>
NearestColors::Reaches NearestColors::reachesAlong(int weight, const ChannelOf& channelOf) const {
    constexpr int OutOfReach = 1 << 28;  // three of them still fit in an int
    Reaches reaches(CubesInARow);
    int low = 0;
    for (Reach& reach : reaches) {
        reach.closest.fill(OutOfReach);
        reach.farthest.fill(OutOfReach);
        const int high = low + CubeSide - 1;
        for (std::size_t place = 0; place < colors_.size(); ++place) {
            const int channel = channelOf(colors_[place]);
            const int outside = std::max({low - channel, channel - high, 0});
            const int across = std::max(high - channel, channel - low);
            reach.closest[place] = weight * outside * outside;
            reach.farthest[place] = weight * across * across;
        }
        low += CubeSide;
    }
    return reaches;
}

std::uint8_t NearestColors::placeOf(Rgb color) {
    const auto red = static_cast<std::size_t>(redOf(color) / CubeSide);
    const auto green = static_cast<std::size_t>(greenOf(color) / CubeSide);
    const auto blue = static_cast<std::size_t>(blueOf(color) / CubeSide);
    Cube& cube = cubes_[(red * CubesInARow + green) * CubesInARow + blue];
    if (cube.count == 0) {
        fillCube(cube, reds_[red], greens_[green], blues_[blue]);
    }

    int shortest = std::numeric_limits<int>::max();
    std::uint8_t best = 0;
    for (const std::uint8_t place : std::span(places_).subspan(cube.start, cube.count)) {
        const int distance = difference(colors_[place], color);
        best = distance < shortest ? place : best;
        shortest = std::min(distance, shortest);
    }
    return best;
}

// A table color can be left out if another one is closer to all of the cube: if its distance
// to the closest point of the cube is more than the other's to the farthest.
void NearestColors::fillCube(Cube& cube, const Reach& red, const Reach& green, const Reach& blue) {
    std::array<int, MostColors> closest;
    int limit = std::numeric_limits<int>::max();
    for (std::size_t place = 0; place < MostColors; ++place) {
        closest[place] = red.closest[place] + green.closest[place] + blue.closest[place];
        limit = std::min(limit, red.farthest[place] + green.farthest[place] + blue.farthest[place]);
    }
    cube.start = static_cast<std::uint32_t>(places_.size());
    for (std::size_t place = 0; place < colors_.size(); ++place) {
        if (closest[place] <= limit) {
            places_.push_back(static_cast<std::uint8_t>(place));
        }
    }
    cube.count = static_cast<std::uint32_t>(places_.size()) - cube.start;
}

double NearestColors::errorFor(const ColorCounter& counter) {
    double sum = 0;
    for (const auto& [color, count] : counter.entries()) {
        sum += static_cast<double>(difference(colorAt(placeOf(color)), color)) * count;
    }
    return sum;
}

}  // namespace snip::recorder::gif
