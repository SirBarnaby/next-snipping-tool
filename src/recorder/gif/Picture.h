#pragma once

#include "core/Image.h"
#include "recorder/gif/Area.h"
#include "recorder/gif/Color.h"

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
    explicit Picture(const Image& image);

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

// The smallest area that holds every pixel that differs. Both pictures have the same size.
[[nodiscard]] Area changedArea(const Picture& before, const Picture& now);

}  // namespace snip::recorder::gif
