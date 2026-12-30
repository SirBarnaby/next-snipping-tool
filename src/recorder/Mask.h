#pragma once

#include "recorder/Area.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace snip::recorder {

// The pixels someone painted over with a round brush, or a whole area.
class Mask {
public:
    Mask(std::uint32_t width, std::uint32_t height);

    struct Point {
        double x = 0;
        double y = 0;

        friend bool operator==(const Point&, const Point&) = default;
    };
    // One movement of a brush that is `size` pixels across.
    void paint(Point from, Point to, double size);
    // Has to lie in the picture.
    void fill(const Area& area);

    [[nodiscard]] bool contains(std::uint32_t x, std::uint32_t y) const noexcept {
        return painted_[std::size_t{y} * width_ + x] != 0;
    }
    // How many pixels of that area are painted.
    [[nodiscard]] std::size_t countIn(const Area& area) const noexcept;
    // Holds everything painted, and little else.
    [[nodiscard]] const Area& area() const noexcept { return area_; }

private:
    std::uint32_t width_;
    std::uint32_t height_;
    std::vector<std::uint8_t> painted_;
    Area area_;
};

}  // namespace snip::recorder
