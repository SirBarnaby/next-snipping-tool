#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "theme/Look.h"

namespace snip::ui {

// The material of Windows' own snipping bar: what lies behind it shines through, blurred. Windows
// only lends that to its own controls, so this makes the same from the frozen picture.
struct Frost {
    look::Color tint;
    double tintShare = 0;   // of how bright it is. The rest comes from behind
    double colorShare = 0;  // of the colors behind it, how much is left
    double noise = 0;       // up to so many steps lighter or darker, by which no bands can be seen
    int blur = 0;           // in pixels
};

// `place` is in pixels of `picture`, and may reach over its edge. `behind` is how bright the
// picture shows there, from 0 to 1, since the screen is dimmed.
[[nodiscard]] Image frosted(const Image& picture, const Rect& place, double behind, const Frost& frost);

}  // namespace snip::ui
