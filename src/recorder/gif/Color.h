#pragma once

#include <cstdint>

namespace snip::recorder::gif {

// A color as 0x00RRGGBB, which is a snip::Image pixel read as one little-endian number.
using Rgb = std::uint32_t;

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

}  // namespace snip::recorder::gif
