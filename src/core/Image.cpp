#include "core/Image.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace snip {

Image::Image(std::uint32_t width, std::uint32_t height)
    : width_(width), height_(height), pixels_(std::size_t{width} * height * BytesPerPixel) {
    if (width == 0 || height == 0) {
        throw std::invalid_argument("Image needs a width and a height");
    }
}

Image::Image(Image&& other) noexcept
    : width_(std::exchange(other.width_, 0)),
      height_(std::exchange(other.height_, 0)),
      pixels_(std::exchange(other.pixels_, {})) {}

Image& Image::operator=(Image&& other) noexcept {
    if (this != &other) {
        width_ = std::exchange(other.width_, 0);
        height_ = std::exchange(other.height_, 0);
        pixels_ = std::exchange(other.pixels_, {});
    }
    return *this;
}

Image Image::fromRows(std::uint32_t width, std::uint32_t height,
                      std::span<const std::byte> source, std::size_t sourceStride) {
    Image image(width, height);
    const std::size_t rowBytes = image.stride();
    // The last row may stop at its last pixel, without the padding.
    if (sourceStride < rowBytes || source.size() < sourceStride * (height - 1) + rowBytes) {
        throw std::invalid_argument("Source is smaller than the image");
    }
    for (std::size_t y = 0; y < height; ++y) {
        std::ranges::copy(source.subspan(y * sourceStride, rowBytes),
                          image.pixels_.begin() + static_cast<std::ptrdiff_t>(y * rowBytes));
    }
    return image;
}

std::span<std::byte> Image::row(std::uint32_t y) {
    if (y >= height_) {
        throw std::out_of_range("Image row");
    }
    return pixels().subspan(y * stride(), stride());
}

std::span<const std::byte> Image::row(std::uint32_t y) const {
    return const_cast<Image&>(*this).row(y);
}

bool Image::isOpaque() const noexcept {
    for (std::size_t i = 3; i < pixels_.size(); i += BytesPerPixel) {
        if (pixels_[i] != std::byte{0xFF}) {
            return false;
        }
    }
    return true;
}

Image multipliedByAlpha(Image picture) {
    const auto pixels = picture.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        const auto alpha = std::to_integer<unsigned>(pixels[i + 3]);
        for (std::size_t color = i; alpha != 255 && color < i + 3; ++color) {
            pixels[color] = static_cast<std::byte>((std::to_integer<unsigned>(pixels[color]) * alpha + 127) / 255);
        }
    }
    return picture;
}

Image onWhite(Image picture) {
    constexpr unsigned White = 255;
    const auto pixels = picture.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        const auto alpha = std::to_integer<unsigned>(pixels[i + 3]);
        for (std::size_t color = i; alpha != 255 && color < i + 3; ++color) {
            pixels[color] = static_cast<std::byte>((std::to_integer<unsigned>(pixels[color]) * alpha + White * (255 - alpha) + 127) / 255);
        }
        pixels[i + 3] = std::byte{255};
    }
    return picture;
}

Image withEdge(Image picture, std::uint8_t gray) {
    if (picture.empty() || !picture.isOpaque()) {
        return picture;
    }
    const auto draw = [&picture, gray](std::uint32_t x, std::uint32_t y) {
        std::ranges::fill(picture.row(y).subspan(x * Image::BytesPerPixel, Image::BytesPerPixel - 1), std::byte{gray});
    };
    for (std::uint32_t x = 0; x < picture.width(); ++x) {
        draw(x, 0);
        draw(x, picture.height() - 1);
    }
    for (std::uint32_t y = 0; y < picture.height(); ++y) {
        draw(0, y);
        draw(picture.width() - 1, y);
    }
    return picture;
}

}  // namespace snip
