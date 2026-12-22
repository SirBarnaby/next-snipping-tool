#pragma once

#include "core/Image.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace snip::recorder {

// What the mouse pointer looks like. Windows has three kinds, which all come down to pixels
// that cover the picture and pixels that change its colors, so they stay visible anywhere.
class PointerShape {
public:
    // Color with alpha, not multiplied by it. `stride` is the length of a row in bytes.
    static PointerShape fromColor(std::uint32_t width, std::uint32_t height,
                                  std::span<const std::byte> bgra, std::size_t stride);
    // Alpha 0 means the color covers the picture, anything else that it changes the picture.
    static PointerShape fromMaskedColor(std::uint32_t width, std::uint32_t height,
                                        std::span<const std::byte> bgra, std::size_t stride);
    // One bit for each pixel: first a mask of `height` rows that keeps the picture where it is
    // set, then as many rows that turn the colors around.
    static PointerShape fromMonochrome(std::uint32_t width, std::uint32_t height,
                                       std::span<const std::byte> bits, std::size_t stride);

    // Draws it with its upper left corner there. Whatever is outside the image is left out.
    void draw(Image& image, int left, int top) const;

private:
    struct Pixel {
        std::uint32_t color = 0;  // 0x00RRGGBB
        std::uint8_t cover = 0;   // how much of the picture it hides, up to 255
        bool turnsColors = false;
    };

    PointerShape(std::uint32_t width, std::uint32_t height);
    template <typename PixelOf>
    static PointerShape make(std::uint32_t width, std::uint32_t height, PixelOf&& pixelOf);

    std::uint32_t width_;
    std::uint32_t height_;
    std::vector<Pixel> pixels_;
};

// The pointer in one frame: its shape, if it was visible, and its upper left corner.
struct PointerPlace {
    std::shared_ptr<const PointerShape> shape;
    int left = 0;
    int top = 0;

    friend bool operator==(const PointerPlace&, const PointerPlace&) = default;
};

}  // namespace snip::recorder
