#pragma once

#include "core/Image.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

// A picture like a photo, made up from numbers, so that no probe needs a real one.
namespace probe {

using snip::Image;

inline void setColor(Image& image, std::uint32_t x, std::uint32_t y, double red, double green, double blue) {
    const auto channel = [](double value) {
        return static_cast<std::byte>(static_cast<int>(std::clamp(value, 0.0, 255.0)));
    };
    const std::array pixel{channel(blue), channel(green), channel(red), std::byte{0xFF}};
    std::memcpy(&image.row(y)[x * Image::BytesPerPixel], pixel.data(), pixel.size());
}

// A number from 0 to 1 that always belongs to the same place.
inline double noiseAt(std::uint32_t x, std::uint32_t y, std::uint32_t layer) {
    std::uint32_t mixed = x * 374761393U + y * 668265263U + layer * 2246822519U;
    mixed = (mixed ^ (mixed >> 13)) * 1274126177U;
    return (mixed ^ (mixed >> 16)) / 4294967295.0;
}

// The same with soft steps, for points that are `size` pixels apart.
inline double softNoise(std::uint32_t x, std::uint32_t y, std::uint32_t size, std::uint32_t layer) {
    const auto soften = [](double part) { return part * part * (3 - 2 * part); };
    const double right = soften(static_cast<double>(x % size) / size);
    const double down = soften(static_cast<double>(y % size) / size);
    const std::uint32_t column = x / size;
    const std::uint32_t row = y / size;
    const double above = std::lerp(noiseAt(column, row, layer), noiseAt(column + 1, row, layer), right);
    const double below =
        std::lerp(noiseAt(column, row + 1, layer), noiseAt(column + 1, row + 1, layer), right);
    return std::lerp(above, below, down);
}

// More grain is harder to pack.
inline Image madeUpPhoto(std::uint32_t width, std::uint32_t height, double grainStrength) {
    Image photo(width, height);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            double light = 0;
            std::uint32_t layer = 0;
            for (std::uint32_t size = 256; size >= 8; size /= 2) {
                light += softNoise(x, y, size, layer++) * size / 504;
            }
            const double warmth = softNoise(x, y, 400, 10) * 0.4 + 0.6;
            const double grain = (noiseAt(x, y, 11) - 0.5) * grainStrength;
            setColor(photo, x, y, 270 * light * warmth + grain, 240 * light + grain, 270 * light * (1.6 - warmth) + grain);
        }
    }
    return photo;
}

}  // namespace probe
