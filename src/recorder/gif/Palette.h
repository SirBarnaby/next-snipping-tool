#pragma once

#include "recorder/ColorChoice.h"
#include "recorder/gif/ColorCounter.h"
#include "recorder/gif/ColorTable.h"

#include <cstddef>
#include <optional>

namespace snip::recorder::gif {

// How to come close to a color that a table doesn't have.
struct Closeness {
    Dithering dithering = Dithering::Diffusion;
    int amount = 75;         // in percent
    bool isForAll = false;   // busy places are dithered too, not only smooth ones
    int ignored = 0;         // what is shown stays if the difference() isn't larger
};

// Which colors a GIF may have.
struct Palette {
    std::size_t most = ColorTable::MostColors;  // in each table, and as many as the only one has
    std::optional<ColorTable> fixed;            // the only table, if there is one
    Closeness closeness;
};

// Whether the colors of all frames have to be counted before the first one is written.
[[nodiscard]] constexpr bool needsAllColors(const ColorChoice& choice) noexcept {
    return choice.mode == ColorMode::AllFrames;
}

// `all` are the colors of all frames, if they are needed. Without them each frame gets its own.
[[nodiscard]] Palette paletteFor(const ColorChoice& choice, const ColorCounter* all = nullptr);

}  // namespace snip::recorder::gif
