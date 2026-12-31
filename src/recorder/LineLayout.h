#pragma once

#include "core/Rect.h"
#include "theme/Look.h"

#include <vector>

namespace snip::recorder {

// One side of the line around the recorded area, as a window of its own. One window around all of
// it would lie over whatever is recorded, and Windows shows games and videos slower under one.
struct LineSide {
    struct Strip {
        Rect place;  // in pixels of the window
        look::Color color;

        friend bool operator==(const Strip&, const Strip&) = default;
    };
    Rect window;  // on the desktop
    std::vector<Strip> strips;
};

// Outside the area and on its own screen only, so there is less or nothing of it where the area
// reaches the edge of the screen.
[[nodiscard]] std::vector<LineSide> layOutLine(const Rect& area, const Rect& screen, unsigned dpi, look::Color accent);

}  // namespace snip::recorder
