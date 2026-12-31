#pragma once

#include "recorder/Area.h"

#include <cstdint>
#include <optional>

// What the editor for GIFs and the window for drawing on a snip share is in this folder.
namespace snip::editing {

using recorder::Area;
using recorder::Extent;

// How much of a picture stays, and how large that becomes.
struct Framing {
    static constexpr std::uint32_t LargestPercent = 400;
    static constexpr std::uint32_t LongestSide = 0xFFFF;  // of a GIF

    Area crop;
    std::optional<Extent> size;  // if it isn't that of the crop

    [[nodiscard]] std::uint32_t width() const noexcept { return size ? size->width : crop.width(); }
    [[nodiscard]] std::uint32_t height() const noexcept { return size ? size->height : crop.height(); }

    // How long a side can become that shows this much of the picture.
    [[nodiscard]] static std::uint32_t longestFor(std::uint32_t side) noexcept;

    // How large it is compared to the crop, rounded.
    [[nodiscard]] std::uint32_t percent() const noexcept;
    // Whether it can have this size, and the crop be shown in it.
    [[nodiscard]] bool isPossible(Extent wanted) const noexcept;
    // The closest that is possible.
    void resize(Extent wanted) noexcept;
    void scaleTo(std::uint32_t wantedPercent) noexcept;
    // This width or this height, and the other one in proportion. One of the two is 0.
    void fitTo(Extent wanted) noexcept;
    // Another part, as much larger or smaller than the picture as this one.
    void cropTo(const Area& part) noexcept;

    friend bool operator==(const Framing&, const Framing&) = default;
};

}  // namespace snip::editing
