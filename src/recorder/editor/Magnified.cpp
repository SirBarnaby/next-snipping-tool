#include "recorder/editor/Magnified.h"

#include <algorithm>
#include <cstddef>

namespace snip::recorder::editor {

Image magnified(const Image& picture, const Area& part, std::uint32_t times) {
    constexpr std::size_t Pixel = Image::BytesPerPixel;
    Image large(part.width() * times, part.height() * times);
    for (std::uint32_t y = 0; y < part.height(); ++y) {
        const auto from = picture.row(part.top + y).subspan(part.left * Pixel, part.width() * Pixel);
        const auto to = large.row(y * times);
        for (std::size_t x = 0; x < part.width(); ++x) {
            for (std::size_t i = 0; i < times; ++i) {
                std::ranges::copy(from.subspan(x * Pixel, Pixel), to.begin() + static_cast<std::ptrdiff_t>((x * times + i) * Pixel));
            }
        }
        for (std::uint32_t i = 1; i < times; ++i) {
            std::ranges::copy(to, large.row(y * times + i).begin());
        }
    }
    return large;
}

}  // namespace snip::recorder::editor
