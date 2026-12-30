#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace snip::recorder {

// A color as 0x00RRGGBB, which is a snip::Image pixel read as one little-endian number.
using Rgb = std::uint32_t;

// The color of an Image's pixel. Its alpha means nothing on a screen, so it is left out.
inline Rgb loadColor(const std::byte* pixel) noexcept {
    Rgb color = 0;
    std::memcpy(&color, pixel, sizeof color);
    return color & 0x00FFFFFF;
}
inline void storeColor(std::byte* pixel, Rgb color) noexcept {
    const Rgb opaque = color | 0xFF000000;
    std::memcpy(pixel, &opaque, sizeof opaque);
}

constexpr int redOf(Rgb color) noexcept { return static_cast<int>((color >> 16) & 0xFF); }
constexpr int greenOf(Rgb color) noexcept { return static_cast<int>((color >> 8) & 0xFF); }
constexpr int blueOf(Rgb color) noexcept { return static_cast<int>(color & 0xFF); }

constexpr Rgb makeRgb(int red, int green, int blue) noexcept {
    return (static_cast<Rgb>(red) << 16) | (static_cast<Rgb>(green) << 8) | static_cast<Rgb>(blue);
}

// Eyes tell greens apart best and blues worst.
constexpr int RedWeight = 3;
constexpr int GreenWeight = 6;
constexpr int BlueWeight = 2;

// How different two colors look, squared. One step in every channel is 11, black to white
// about 715,000.
constexpr int difference(Rgb a, Rgb b) noexcept {
    const int red = redOf(a) - redOf(b);
    const int green = greenOf(a) - greenOf(b);
    const int blue = blueOf(a) - blueOf(b);
    return RedWeight * red * red + GreenWeight * green * green + BlueWeight * blue * blue;
}

// The same for two colors that are this far apart in every channel.
constexpr int stepsApart(std::uint32_t steps) noexcept {
    return static_cast<int>(steps * steps) * (RedWeight + GreenWeight + BlueWeight);
}

}  // namespace snip::recorder
