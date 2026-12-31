#include "recorder/editor/Magnified.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>

namespace snip::recorder::editor {

Image magnified(const Image& picture, const Area& part, std::uint32_t times) {
    constexpr std::size_t Pixel = Image::BytesPerPixel;
    Image large(part.width() * times, part.height() * times);
    for (std::uint32_t y = 0; y < part.height(); ++y) {
        const auto from = picture.row(part.top + y).subspan(part.left * Pixel, part.width() * Pixel);
        const auto to = large.row(y * times);
        for (std::size_t x = 0; x < part.width(); ++x) {
            std::array<std::byte, Pixel> color{};  // all at once, which is much quicker than one after the other
            std::memcpy(color.data(), &from[x * Pixel], Pixel);
            for (std::size_t i = 0; i < times; ++i) {
                std::memcpy(&to[(x * times + i) * Pixel], color.data(), Pixel);
            }
        }
        for (std::uint32_t i = 1; i < times; ++i) {
            std::ranges::copy(to, large.row(y * times + i).begin());
        }
    }
    return large;
}

}  // namespace snip::recorder::editor
