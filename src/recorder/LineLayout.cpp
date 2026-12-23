#include "recorder/LineLayout.h"

#include "theme/AccentLine.h"

#include <array>
#include <cstddef>

namespace snip::recorder {

std::vector<LineSide> layOutLine(const Rect& area, const Rect& screen, unsigned dpi, look::Color accent) {
    const look::DoubleOutline outline = look::doubleOutlineAround(area, look::scaled(look::LineWidth, dpi));
    struct Ring {
        const std::array<Rect, 4>& sides;
        look::Color color;
    };
    const std::array<Ring, 3> rings = {Ring{outline.inner, look::DoubleOutline::InnerColor},
                                       Ring{outline.line, accent},
                                       Ring{outline.outer, look::DoubleOutline::OuterColor}};
    std::vector<LineSide> windows;
    for (std::size_t side = 0; side < 4; ++side) {
        Rect window = outline.inner[side].united(outline.line[side]).united(outline.outer[side]);
        if (side >= 2) {  // the corners belong to the sides above and below
            window.top = area.top;
            window.bottom = area.bottom;
        }
        window = window.intersected(screen);
        if (window.empty()) {
            continue;
        }
        LineSide& made = windows.emplace_back(LineSide{.window = window, .strips = {}});
        for (const Ring& ring : rings) {
            for (const Rect& strip : ring.sides) {
                if (const Rect part = strip.intersected(window); !part.empty()) {
                    made.strips.push_back({part.moved(-window.left, -window.top), ring.color});
                }
            }
        }
    }
    return windows;
}

}  // namespace snip::recorder
