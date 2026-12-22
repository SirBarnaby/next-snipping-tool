#pragma once

#include "recorder/Color.h"
#include "recorder/gif/ColorCounter.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace snip::recorder::gif {

// Finds the closest color of a table, fast enough to ask for every pixel. It splits all colors
// into small cubes, and works out once for each cube which table colors can be the closest to
// anything in it. Most cubes leave only a few.
class NearestColors {
public:
    // At least one color and at most 256.
    explicit NearestColors(std::span<const Rgb> colors);

    // Of colors that are equally close, the first in the table.
    [[nodiscard]] std::uint8_t placeOf(Rgb color);
    [[nodiscard]] Rgb colorAt(std::uint8_t place) const noexcept { return colors_[place]; }

    // How far off the counted colors would be, added up over all pixels.
    [[nodiscard]] double errorFor(const ColorCounter& counter);

private:
    static constexpr std::size_t MostColors = 256;
    static constexpr int CubeBits = 5;  // of each channel
    static constexpr int CubeSide = 1 << (8 - CubeBits);
    static constexpr std::size_t CubesInARow = std::size_t{1} << CubeBits;

    struct Cube {
        std::uint32_t start = 0;  // in places_
        std::uint32_t count = 0;  // none until someone asks for a color in it
    };
    // The distances from every table color to one slice of cubes, along one channel.
    struct Reach {
        std::array<int, MostColors> closest;
        std::array<int, MostColors> farthest;
    };
    using Reaches = std::vector<Reach>;

    template <typename ChannelOf>
    [[nodiscard]] Reaches reachesAlong(int weight, const ChannelOf& channelOf) const;
    void fillCube(Cube& cube, const Reach& red, const Reach& green, const Reach& blue);

    std::vector<Rgb> colors_;
    Reaches reds_;
    Reaches greens_;
    Reaches blues_;
    std::vector<Cube> cubes_;
    std::vector<std::uint8_t> places_;
};

}  // namespace snip::recorder::gif
