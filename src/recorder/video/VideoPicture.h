#pragma once

#include "core/Image.h"
#include "recorder/Area.h"
#include "recorder/Clip.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// What a clip is like as a video: its size, its times and its colors. Without Windows, see VideoFile.
namespace snip::recorder::video {

struct VideoSize {
    Extent picture;  // what is drawn of the clip
    Extent whole;    // with the last column and row once more where that is an odd number
};
// As large as the clip, if Windows' own encoder takes that. What is too large gets smaller, and something tiny
// twice as large, three times and so on.
[[nodiscard]] VideoSize videoSize(Extent clip) noexcept;

// Windows counts like this.
using Time = std::chrono::duration<std::int64_t, std::ratio<1, 10'000'000>>;
struct VideoFrame {
    std::size_t frame = 0;  // in the clip
    Time start{0};
    Time length{0};
};
// In the order they play. One that shows for long comes again each second, or players couldn't jump to its middle.
[[nodiscard]] std::vector<VideoFrame> videoFrames(const Clip& clip);

// How a video describes its colors. Small ones have always done it in another way than large ones, and some players
// only go by the size.
enum class Matrix { Bt601, Bt709 };
[[nodiscard]] constexpr Matrix matrixFor(Extent whole) noexcept {
    return whole.height > 576 ? Matrix::Bt709 : Matrix::Bt601;
}

// How many bytes one picture has as NV12: how light each pixel is, and then one color for each square of four.
[[nodiscard]] constexpr std::size_t bytesOf(Extent whole) noexcept {
    return std::size_t{whole.width} * whole.height / 2 * 3;
}
// `to` has bytesOf(whole). What the alpha of the picture says doesn't count, as in a GIF.
void toNv12(const Image& picture, Extent whole, std::span<std::byte> to);

}  // namespace snip::recorder::video
