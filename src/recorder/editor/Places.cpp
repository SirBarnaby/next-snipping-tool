#include "recorder/editor/Places.h"

#include <algorithm>
#include <cmath>

namespace snip::recorder::editor {

double StripPlace::leftOf(std::size_t frame) const noexcept {
    return before + static_cast<double>(frame) * frameWidth - scrolled;
}

std::size_t StripPlace::firstFrom(double x) const noexcept {
    const double place = std::round((x + scrolled - before) / frameWidth);
    return static_cast<std::size_t>(std::clamp(place, 0.0, static_cast<double>(frames) - 1));
}

std::size_t StripPlace::lastUntil(double x) const noexcept { return firstFrom(x - frameWidth); }

double StripPlace::scrollSpeed(double x) const noexcept {
    constexpr double Edge = 48;
    constexpr double Fastest = 300;  // edges in a second, or it would take minutes to the far end
    const double fromLeft = std::clamp((Edge - x) / Edge, 0.0, 2.0);
    const double fromRight = std::clamp((x - (width - Edge)) / Edge, 0.0, 2.0);
    return (fromRight * fromRight - fromLeft * fromLeft) * Edge * Fastest / 4;
}

}  // namespace snip::recorder::editor
