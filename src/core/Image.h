#pragma once

#include "core/Rect.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace snip {

// A picture in memory: 8-bit BGRA, top row first, rows packed with no padding.
// Capture produces it; the preview, clipboard, file writer and GIF encoder read it.
class Image {
public:
    static constexpr std::size_t BytesPerPixel = 4;

    Image() = default;
    Image(std::uint32_t width, std::uint32_t height);

    // A moved-from Image is empty, with no size left behind.
    Image(Image&& other) noexcept;
    Image& operator=(Image&& other) noexcept;
    Image(const Image&) = default;
    Image& operator=(const Image&) = default;
    ~Image() = default;

    // Copies rows that may be padded, as mapped GPU textures are.
    // Throws std::invalid_argument when the source is too small for the size given.
    static Image fromRows(std::uint32_t width, std::uint32_t height,
                          std::span<const std::byte> source, std::size_t sourceStride);

    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] std::size_t stride() const noexcept { return width_ * BytesPerPixel; }
    [[nodiscard]] bool empty() const noexcept { return pixels_.empty(); }
    [[nodiscard]] Rect whole() const noexcept { return {0, 0, static_cast<int>(width_), static_cast<int>(height_)}; }

    [[nodiscard]] std::span<std::byte> pixels() noexcept { return pixels_; }
    [[nodiscard]] std::span<const std::byte> pixels() const noexcept { return pixels_; }
    [[nodiscard]] std::span<std::byte> row(std::uint32_t y);
    [[nodiscard]] std::span<const std::byte> row(std::uint32_t y) const;
    // Only a freeform snip has anything to see through.
    [[nodiscard]] bool isOpaque() const noexcept;

private:
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    std::vector<std::byte> pixels_;
};

// Colors multiplied by their alpha, as Windows' own drawing wants them. Files, and all pictures
// here, have them without.
[[nodiscard]] Image multipliedByAlpha(Image picture);
// As it looks on white paper, for a file that can't keep what is see-through.
[[nodiscard]] Image onWhite(Image picture);
// With a gray line of one pixel along its edge, so that a white picture can be told from what is
// white behind it. A picture with see-through parts has a shape of its own and stays as it is.
[[nodiscard]] Image withEdge(Image picture, std::uint8_t gray);

}  // namespace snip
