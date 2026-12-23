#pragma once

#include "recorder/gif/ColorCounter.h"

#include <cstddef>
#include <span>
#include <vector>

namespace snip::recorder::gif {

// At most `most` colors that stand in for all the counted ones with the least visible change.
// Colors that cover a large part of the picture are kept exactly.
std::vector<Rgb> reduceColors(std::span<const ColorCounter::Entry> colors, std::size_t most);

}  // namespace snip::recorder::gif
