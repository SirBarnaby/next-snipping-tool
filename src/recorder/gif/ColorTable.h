#pragma once

#include "recorder/gif/Color.h"
#include "recorder/gif/ColorCounter.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace snip::recorder::gif {

// The colors a frame may use. A color's place in colors() never changes, so a table that
// grows still fits the frames written with it before.
class ColorTable {
public:
    // GIF has 256 values, and one of them means "leave the pixel as it is".
    static constexpr std::size_t MostColors = 255;

    // Every counted color if they fit, otherwise the closest `most` colors.
    static ColorTable forColors(const ColorCounter& counter, std::size_t most = MostColors);

    [[nodiscard]] std::span<const Rgb> colors() const noexcept { return colors_; }

    [[nodiscard]] std::optional<std::uint8_t> find(Rgb color) const noexcept;

    // Adds the colors that are missing, or none of them if they don't all fit.
    bool tryAdd(const ColorCounter& counter);

private:
    explicit ColorTable(std::vector<Rgb> colors);

    static constexpr std::size_t SlotCount = 1024;

    std::vector<Rgb> colors_;
    std::array<std::uint16_t, SlotCount> slots_{};  // place in colors_ plus one, 0 when free
};

}  // namespace snip::recorder::gif
