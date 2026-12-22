#pragma once

#include <cstdint>

namespace snip::recorder::gif {

// Part of a picture. The right and bottom edges are the first pixels outside it.
struct Area {
    std::uint32_t left = 0;
    std::uint32_t top = 0;
    std::uint32_t right = 0;
    std::uint32_t bottom = 0;

    [[nodiscard]] std::uint32_t width() const noexcept { return right - left; }
    [[nodiscard]] std::uint32_t height() const noexcept { return bottom - top; }
    [[nodiscard]] bool empty() const noexcept { return left >= right || top >= bottom; }

    friend bool operator==(const Area&, const Area&) = default;
};

}  // namespace snip::recorder::gif
