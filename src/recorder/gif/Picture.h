#pragma once

#include "core/Image.h"
#include "recorder/Area.h"
#include "recorder/Color.h"
#include "recorder/gif/ColorCounter.h"

#include <cstdint>
#include <span>
#include <vector>

namespace snip::recorder::gif {

// Not a color, so every color differs from it. Stands for pixels that were never drawn.
inline constexpr Rgb NothingYet = 0xFF000000;

// A picture as plain colors, without the alpha that a screen's pixels carry along.
class Picture {
public:
    Picture(std::uint32_t width, std::uint32_t height);  // every pixel is NothingYet

    // Takes the colors of an image of the same size, in this area.
    void copy(const Image& image, const Area& area);

    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] std::span<Rgb> row(std::uint32_t y) noexcept {
        return std::span(colors_).subspan(std::size_t{y} * width_, width_);
    }
    [[nodiscard]] std::span<const Rgb> row(std::uint32_t y) const noexcept {
        return std::span(colors_).subspan(std::size_t{y} * width_, width_);
    }

private:
    std::uint32_t width_;
    std::uint32_t height_;
    std::vector<Rgb> colors_;
};

// The smallest area that holds every pixel that differs. Both pictures have the same size, and are
// the same outside of `within`.
[[nodiscard]] Area changedArea(const Picture& before, const Picture& now, const Area& within);

// Adds the colors of the pixels in the area that differ to what is counted already.
void countNewColors(const Picture& before, const Picture& now, const Area& area,
                    ColorCounter& counter);

}  // namespace snip::recorder::gif
