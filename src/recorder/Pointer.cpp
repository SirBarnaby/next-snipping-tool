#include "recorder/Pointer.h"

#include "recorder/Color.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace snip::recorder {
namespace {

constexpr Rgb White = 0x00FFFFFF;

Rgb mix(Rgb under, Rgb over, unsigned cover) {
    Rgb mixed = 0;
    for (const unsigned shift : {0U, 8U, 16U}) {
        const unsigned below = (under >> shift) & 0xFF;
        const unsigned above = (over >> shift) & 0xFF;
        mixed |= ((below * (255 - cover) + above * cover + 127) / 255) << shift;
    }
    return mixed;
}

}  // namespace

PointerShape::PointerShape(std::uint32_t width, std::uint32_t height)
    : width_(width), pixels_(std::size_t{width} * height) {}

PointerShape PointerShape::fromColor(std::uint32_t width, std::uint32_t height,
                                     std::span<const std::byte> bgra, std::size_t stride) {
    const Image image = Image::fromRows(width, height, bgra, stride);
    PointerShape shape(width, height);
    for (std::size_t i = 0; i < shape.pixels_.size(); ++i) {
        const std::byte* const pixel = &image.pixels()[i * Image::BytesPerPixel];
        shape.pixels_[i] = {.color = loadColor(pixel),
                            .cover = std::to_integer<std::uint8_t>(pixel[3])};
    }
    return shape;
}

PointerShape PointerShape::fromMaskedColor(std::uint32_t width, std::uint32_t height,
                                           std::span<const std::byte> bgra, std::size_t stride) {
    PointerShape shape = fromColor(width, height, bgra, stride);
    for (Pixel& pixel : shape.pixels_) {
        pixel.turnsColors = pixel.cover != 0;
        pixel.cover = pixel.turnsColors ? 0 : 255;
    }
    return shape;
}

PointerShape PointerShape::fromMonochrome(std::uint32_t width, std::uint32_t height,
                                          std::span<const std::byte> bits, std::size_t stride) {
    const std::size_t rowBytes = (std::size_t{width} + 7) / 8;
    if (height == 0 || stride < rowBytes ||
        bits.size() < (std::size_t{height} * 2 - 1) * stride + rowBytes) {
        throw std::invalid_argument("The pointer has fewer pixels than its size says");
    }
    const auto isSet = [&](std::size_t x, std::size_t y) {
        return (std::to_integer<unsigned>(bits[y * stride + x / 8]) >> (7 - x % 8) & 1) != 0;
    };
    PointerShape shape(width, height);
    for (std::size_t i = 0; i < shape.pixels_.size(); ++i) {
        const bool keeps = isSet(i % width, i / width);
        const bool turns = isSet(i % width, i / width + height);
        shape.pixels_[i] = {.color = turns ? White : 0,
                            .cover = static_cast<std::uint8_t>(keeps ? 0 : 255),
                            .turnsColors = keeps && turns};
    }
    return shape;
}

PointerShape PointerShape::fromPixels(std::uint32_t width, std::vector<Pixel> pixels) {
    PointerShape shape(width, 0);
    shape.pixels_ = std::move(pixels);
    return shape;
}

void PointerShape::draw(Image& image, int left, int top) const {
    for (std::size_t i = 0; i < pixels_.size(); ++i) {
        const auto x = left + static_cast<std::int64_t>(i % width_);
        const auto y = top + static_cast<std::int64_t>(i / width_);
        if (x < 0 || x >= image.width() || y < 0 || y >= image.height()) {
            continue;
        }
        const Pixel& pixel = pixels_[i];
        std::byte* const target =
            &image.pixels()[static_cast<std::size_t>(y * image.width() + x) * Image::BytesPerPixel];
        const Rgb under = loadColor(target);
        storeColor(target, pixel.turnsColors ? under ^ pixel.color
                                             : mix(under, pixel.color, pixel.cover));
    }
}

Area PointerPlace::area() const noexcept {
    const auto inside = [](std::int64_t place) {
        return static_cast<std::uint32_t>(std::max<std::int64_t>(place, 0));
    };
    return {.left = inside(left),
            .top = inside(top),
            .right = inside(std::int64_t{left} + shape->width()),
            .bottom = inside(std::int64_t{top} + shape->height())};
}

}  // namespace snip::recorder
