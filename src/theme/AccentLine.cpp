#include "theme/AccentLine.h"

#include <algorithm>
#include <cmath>

namespace snip::look {

namespace {

// From here on an accent is light enough to be seen on the dimmed screen by itself. The
// brightest thing there is white at 40%, and 3 to 1 is what WCAG asks of lines.
constexpr double LightFrom = 0.5;

double brightness(Color color) noexcept {
    const auto channel = [](std::uint8_t value) {
        const double part = value / 255.0;
        return part <= 0.04045 ? part / 12.92 : std::pow((part + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(color.red) + 0.7152 * channel(color.green) + 0.0722 * channel(color.blue);
}

Rect grown(const Rect& area, int by) noexcept {
    return {area.left - by, area.top - by, area.right + by, area.bottom + by};
}

// A frame of that width just outside the area: above, below, left and right.
std::array<Rect, 4> frameAround(const Rect& area, int width) noexcept {
    return {Rect{area.left - width, area.top - width, area.right + width, area.top},
            Rect{area.left - width, area.bottom, area.right + width, area.bottom + width},
            Rect{area.left - width, area.top, area.left, area.bottom},
            Rect{area.right, area.top, area.right + width, area.bottom}};
}

}  // namespace

Color edgeBeside(Color accent) noexcept {
    return brightness(accent) >= LightFrom ? rgb(0x000000) : rgb(0xFFFFFF);
}

double contrast(Color a, Color b) noexcept {
    const double first = brightness(a);
    const double second = brightness(b);
    return (std::max(first, second) + 0.05) / (std::min(first, second) + 0.05);
}

Color readable(Color accent, const AccentShades& shades, Color beside) noexcept {
    // Thin letters in a color look weaker on black than on white, so they need more there.
    const bool isOnDark = brightness(beside) < 0.18;
    const double enough = isOnDark ? 7 : 4;
    const auto isEnough = [&](Color color) { return contrast(color, beside) >= enough; };
    if (isEnough(accent)) {
        return accent;
    }
    const auto& others = isOnDark ? shades.lighter : shades.darker;
    const auto found = std::ranges::find_if(others, isEnough);
    return found == others.end() ? others.back() : *found;
}

Outline outlineAround(const Rect& area, int width) noexcept {
    return {.line = frameAround(area, width), .edge = frameAround(grown(area, width), EdgeWidth)};
}

DoubleOutline doubleOutlineAround(const Rect& area, int width) noexcept {
    return {.inner = frameAround(area, EdgeWidth),
            .line = frameAround(grown(area, EdgeWidth), width),
            .outer = frameAround(grown(area, EdgeWidth + width), EdgeWidth)};
}

}  // namespace snip::look
