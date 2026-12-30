#pragma once

#include "core/Image.h"
#include "recorder/gif/Palette.h"

namespace snip::recorder::gif {

// Gives a picture the colors that it would have as the only frame of a GIF.
void reduceColorsOf(Image& image, const Palette& palette);

}  // namespace snip::recorder::gif
