#include "recorder/Pointer.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace snip::recorder {
namespace {

constexpr std::uint32_t ColorBits = 0x00FFFFFF;
constexpr std::uint32_t White = 0x00FFFFFF;

void checkSize(std::span<const std::byte> bytes, std::size_t rows, std::size_t stride,
               std::size_t rowBytes) {
    if (rows == 0 || stride < rowBytes || bytes.size() < (rows - 1) * stride + rowBytes) {
        throw std::invalid_argument("The pointer has fewer pixels than its size says");
    }
}

std::uint32_t pixelAt(std::span<const std::byte> bgra, std::size_t stride, std::uint32_t x,
                      std::uint32_t y) {
    std::uint32_t pixel = 0;
    std::memcpy(&pixel, &bgra[y * stride + x * sizeof pixel], sizeof pixel);
    return pixel;
}

std::uint32_t mix(std::uint32_t under, std::uint32_t over, unsigned cover) {
    std::uint32_t mixed = 0;
    for (const unsigned shift : {0U, 8U, 16U}) {
        const unsigned below = (under >> shift) & 0xFF;
        const unsigned above = (over >> shift) & 0xFF;
        mixed |= ((below * (255 - cover) + above * cover + 127) / 255) << shift;
    }
    return mixed;
}

}  // namespace

PointerShape::PointerShape(std::uint32_t width, std::uint32_t height)
    : width_(width), height_(height), pixels_(std::size_t{width} * height) {}

template <typename PixelOf>
PointerShape PointerShape::make(std::uint32_t width, std::uint32_t height, PixelOf&& pixelOf) {
    PointerShape shape(width, height);
    auto next = shape.pixels_.begin();
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            *next++ = pixelOf(x, y);
        }
    }
    return shape;
}

PointerShape PointerShape::fromColor(std::uint32_t width, std::uint32_t height,
                                     std::span<const std::byte> bgra, std::size_t stride) {
    checkSize(bgra, height, stride, width * sizeof(std::uint32_t));
    return make(width, height, [&](std::uint32_t x, std::uint32_t y) {
        const std::uint32_t pixel = pixelAt(bgra, stride, x, y);
        return Pixel{.color = pixel & ColorBits, .cover = static_cast<std::uint8_t>(pixel >> 24)};
    });
}

PointerShape PointerShape::fromMaskedColor(std::uint32_t width, std::uint32_t height,
                                           std::span<const std::byte> bgra, std::size_t stride) {
    checkSize(bgra, height, stride, width * sizeof(std::uint32_t));
    return make(width, height, [&](std::uint32_t x, std::uint32_t y) {
        const std::uint32_t pixel = pixelAt(bgra, stride, x, y);
        const bool turnsColors = pixel >> 24 != 0;
        return Pixel{.color = pixel & ColorBits,
                     .cover = turnsColors ? std::uint8_t{0} : std::uint8_t{255},
                     .turnsColors = turnsColors};
    });
}

PointerShape PointerShape::fromMonochrome(std::uint32_t width, std::uint32_t height,
                                          std::span<const std::byte> bits, std::size_t stride) {
    checkSize(bits, std::size_t{height} * 2, stride, (std::size_t{width} + 7) / 8);
    const auto isSet = [&](std::uint32_t x, std::size_t y) {
        return (std::to_integer<unsigned>(bits[y * stride + x / 8]) >> (7 - x % 8) & 1) != 0;
    };
    return make(width, height, [&](std::uint32_t x, std::uint32_t y) {
        const bool keeps = isSet(x, y);
        const bool turns = isSet(x, std::size_t{y} + height);
        return Pixel{.color = turns ? White : 0,
                     .cover = keeps ? std::uint8_t{0} : std::uint8_t{255},
                     .turnsColors = keeps && turns};
    });
}

void PointerShape::draw(Image& image, int left, int top) const {
    const auto firstInside = [](int start) { return static_cast<std::uint32_t>(std::max(-start, 0)); };
    const auto endInside = [](int start, std::uint32_t size, std::uint32_t limit) {
        return static_cast<std::uint32_t>(
            std::clamp<std::int64_t>(std::int64_t{limit} - start, 0, size));
    };
    for (std::uint32_t y = firstInside(top); y < endInside(top, height_, image.height()); ++y) {
        const auto row = image.pixels().subspan(
            static_cast<std::size_t>(std::int64_t{top} + y) * image.stride(), image.stride());
        for (std::uint32_t x = firstInside(left); x < endInside(left, width_, image.width()); ++x) {
            const Pixel& pixel = pixels_[std::size_t{y} * width_ + x];
            std::byte* const target =
                &row[static_cast<std::size_t>(std::int64_t{left} + x) * Image::BytesPerPixel];
            std::uint32_t under = 0;
            std::memcpy(&under, target, sizeof under);
            const std::uint32_t color = pixel.turnsColors
                                            ? (under ^ pixel.color) & ColorBits
                                            : mix(under & ColorBits, pixel.color, pixel.cover);
            under = (under & ~ColorBits) | color;
            std::memcpy(target, &under, sizeof under);
        }
    }
}

}  // namespace snip::recorder
