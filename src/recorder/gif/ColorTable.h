#pragma once

#include "recorder/Color.h"
#include "recorder/gif/ColorCounter.h"
#include "recorder/gif/ColorReducer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace snip::recorder::gif {

// What a frame has for each pixel: this, or the value of a color.
inline constexpr std::uint8_t Unchanged = 0;
constexpr std::uint8_t valueAt(std::size_t place) noexcept {
    return static_cast<std::uint8_t>(place + 1);
}

// The colors a frame may use. A color's place in colors() never changes, so a table that
// grows still fits the frames written with it before.
class ColorTable {
public:
    // GIF has 256 values, and one of them is Unchanged.
    static constexpr std::size_t MostColors = 255;

    // Every counted color if they fit, otherwise the closest `most` colors.
    static ColorTable forColors(const ColorCounter& counter, std::size_t most = MostColors, Care care = Care::Quick);

    // Exactly these, each one once and at most MostColors.
    static ColorTable ofThese(std::vector<Rgb> colors) { return ColorTable(std::move(colors)); }

    [[nodiscard]] std::span<const Rgb> colors() const noexcept { return colors_; }

    [[nodiscard]] std::optional<std::uint8_t> find(Rgb color) const noexcept;

    // Adds colors that it doesn't have yet, and has room for.
    void add(const ColorCounter& missing);

private:
    explicit ColorTable(std::vector<Rgb> colors);
    [[nodiscard]] std::size_t slotOf(Rgb color) const noexcept;

    static constexpr std::size_t SlotCount = 1024;

    std::vector<Rgb> colors_;
    std::array<std::uint16_t, SlotCount> slots_{};  // place in colors_ plus one, 0 when free
};

}  // namespace snip::recorder::gif
