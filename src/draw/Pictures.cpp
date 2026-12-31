#include "draw/Pictures.h"

#include "recorder/Resizer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

namespace snip::draw {
namespace {

constexpr std::size_t Pixel = Image::BytesPerPixel;

std::size_t bytes(int pixels) { return static_cast<std::size_t>(pixels) * Pixel; }

// From left to right, without those that lie in others.
using Stretches = std::vector<std::pair<int, int>>;

// What stays bright in a row.
Stretches brightIn(std::span<const Rect> places, int row) {
    Stretches all;
    for (const Rect& place : places) {
        if (row >= place.top && row < place.bottom && place.left < place.right) {
            all.emplace_back(place.left, place.right);
        }
    }
    std::ranges::sort(all);
    return all;
}

}  // namespace

Image turnedPicture(const Image& picture, int turns) {
    if (turns % 4 == 0) {
        return picture;
    }
    // In small squares, because going down a large picture pixel by pixel takes many times as long.
    constexpr std::uint32_t Side = 32;
    const std::uint32_t width = picture.width();
    const std::uint32_t height = picture.height();
    const Extent size = turnedSize({.width = width, .height = height}, turns);
    Image result(size.width, size.height);
    const std::byte* const from = picture.pixels().data();
    std::byte* const to = result.pixels().data();
    const auto placeOf = [&](std::size_t x, std::size_t y) {
        switch (turns % 4) {
            case 1: return x * size.width + (height - 1 - y);
            case 2: return (height - 1 - y) * size.width + (width - 1 - x);
            default: return (width - 1 - x) * size.width + y;
        }
    };
    for (std::uint32_t top = 0; top < height; top += Side) {
        for (std::uint32_t left = 0; left < width; left += Side) {
            for (std::size_t y = top; y < std::min(top + Side, height); ++y) {
                for (std::size_t x = left; x < std::min(left + Side, width); ++x) {
                    std::memcpy(to + placeOf(x, y) * Pixel, from + (y * width + x) * Pixel, Pixel);
                }
            }
        }
    }
    return result;
}

void dimAround(Image& picture, std::span<const Rect> bright, const Rect& part, int percent) {
    const Rect area = part.intersected(picture.whole());
    std::array<std::byte, 256> darker{};
    for (std::size_t i = 0; i < darker.size(); ++i) {
        darker[i] = static_cast<std::byte>((i * static_cast<std::size_t>(100 - percent) + 50) / 100);
    }
    for (int y = area.top; y < area.bottom; ++y) {
        const auto row = picture.row(static_cast<std::uint32_t>(y));
        const auto dim = [&](int left, int right) {
            for (std::size_t i = bytes(left); i < bytes(std::max(left, right)); i += Pixel) {
                for (std::size_t color = i; color < i + 3; ++color) {
                    row[color] = darker[std::to_integer<std::size_t>(row[color])];
                }
            }
        };
        int at = area.left;
        for (const auto& [left, right] : brightIn(bright, y)) {
            dim(at, std::min(left, area.right));
            at = std::max(at, right);
        }
        dim(at, area.right);
    }
}

Image partOf(const Image& picture, const Area& part, Extent size, bool isOpaque) {
    Image result(part.width(), part.height());
    for (std::uint32_t y = 0; y < part.height(); ++y) {
        std::ranges::copy(picture.row(part.top + y).subspan(part.left * Pixel, part.width() * Pixel), result.row(y).begin());
    }
    const Extent now{.width = part.width(), .height = part.height()};
    if (size == now) {
        return result;
    }
    recorder::Resizer resizer(now, size);
    if (!isOpaque) {
        resizer.keepAlpha();
    }
    Image resized(size.width, size.height);
    (void)resizer.resize(result, resized, 0, result.height());
    return resized;
}

Image withBorder(Image picture, const Border& border) {
    if (border.width <= 0) {
        return picture;
    }
    const auto width = static_cast<std::uint32_t>(border.width);
    Image result(picture.width() + 2 * width, picture.height() + 2 * width);
    const std::uint32_t color = border.color | 0xFF000000;
    for (std::size_t i = 0; i < result.pixels().size(); i += Pixel) {
        std::memcpy(&result.pixels()[i], &color, sizeof color);
    }
    for (std::uint32_t y = 0; y < picture.height(); ++y) {
        std::ranges::copy(picture.row(y), result.row(width + y).begin() + static_cast<std::ptrdiff_t>(width * Pixel));
    }
    return result;
}

}  // namespace snip::draw
