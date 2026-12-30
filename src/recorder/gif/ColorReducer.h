#pragma once

#include "recorder/gif/ColorCounter.h"

#include <cstddef>
#include <span>
#include <vector>

namespace snip::recorder::gif {

enum class Care {
    Quick,     // close colors are joined first, which also makes smaller files
    Thorough,  // as many colors as there may be. For one table that many frames have to share
};

// At most `most` colors that stand in for all the counted ones with the least visible change.
// Colors that cover a large part of the picture are kept exactly.
std::vector<Rgb> reduceColors(std::span<const ColorCounter::Entry> colors, std::size_t most, Care care = Care::Quick);

}  // namespace snip::recorder::gif
