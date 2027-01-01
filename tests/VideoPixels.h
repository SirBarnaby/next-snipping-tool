#pragma once

#include "recorder/video/VideoPicture.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

// What a player makes of a video's pictures.
namespace snip::test {

// One pixel of a picture as NV12, by the book, as 0x00RRGGBB.
inline std::uint32_t playedAt(std::span<const std::byte> picture, recorder::Extent whole, std::uint32_t x, std::uint32_t y) {
    const auto at = [picture](std::size_t place) { return std::to_integer<int>(picture[place]); };
    const auto byte = [](double value) { return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0, 255.0))); };
    const std::size_t colors = std::size_t{whole.width} * whole.height + std::size_t{y} / 2 * whole.width + x / 2 * 2;
    const double light = 1.164383 * (at(std::size_t{y} * whole.width + x) - 16);
    const double blue = at(colors) - 128;
    const double red = at(colors + 1) - 128;
    if (recorder::video::matrixFor(whole) == recorder::video::Matrix::Bt709) {
        return byte(light + 1.792741 * red) << 16 | byte(light - 0.213249 * blue - 0.532909 * red) << 8 | byte(light + 2.112402 * blue);
    }
    return byte(light + 1.596027 * red) << 16 | byte(light - 0.391762 * blue - 0.812968 * red) << 8 | byte(light + 2.017232 * blue);
}

// How far apart two colors are, in the channel where they are farthest apart.
inline int farthest(std::uint32_t a, std::uint32_t b) {
    int most = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        most = std::max(most, std::abs(static_cast<int>(a >> shift & 0xFF) - static_cast<int>(b >> shift & 0xFF)));
    }
    return most;
}

}  // namespace snip::test
