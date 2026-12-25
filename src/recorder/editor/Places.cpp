#include "recorder/editor/Places.h"

#include "theme/Look.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace snip::recorder::editor {

PicturePlace::PicturePlace(const View& view, double roomWidth, double roomHeight, double pixel) : crop_(view.crop), pixel_(pixel) {
    const double width = view.width();
    const double height = view.height();
    const double fit = std::min({1.0, roomWidth / pixel / width, roomHeight / pixel / height});
    const auto fitted = [fit](double length) {
        return static_cast<std::uint32_t>(std::max(1.0, std::floor(length * std::max(fit, 0.0) + 1e-6)));
    };
    pixels_ = {.width = fitted(width), .height = fitted(height)};
    const auto centered = [pixel](double room, double length) {
        return std::max(0.0, std::floor((room / pixel - length) / 2)) * pixel;
    };
    box_ = {.left = centered(roomWidth, pixels_.width),
            .top = centered(roomHeight, pixels_.height),
            .width = pixels_.width * pixel,
            .height = pixels_.height * pixel};
}

Mask::Point PicturePlace::toRecorded(double x, double y) const noexcept {
    return {.x = crop_.left + (x - box_.left) * crop_.width() / box_.width,
            .y = crop_.top + (y - box_.top) * crop_.height() / box_.height};
}

Box PicturePlace::ofRecorded(const Area& area) const noexcept {
    const double across = box_.width / crop_.width();
    const double along = box_.height / crop_.height();
    return {.left = box_.left + (static_cast<double>(area.left) - crop_.left) * across,
            .top = box_.top + (static_cast<double>(area.top) - crop_.top) * along,
            .width = area.width() * across,
            .height = area.height() * along};
}

std::array<BoxLine, 3> PicturePlace::linesAround(const Area& area) const noexcept {
    const Box place = ofRecorded(area);
    const double left = std::floor(place.left / pixel_ + 1e-6);
    const double top = std::floor(place.top / pixel_ + 1e-6);
    const double right = std::ceil((place.left + place.width) / pixel_ - 1e-6);
    const double bottom = std::ceil((place.top + place.height) / pixel_ - 1e-6);
    const int accent = look::scaled(look::LineWidth, static_cast<unsigned>(std::lround(96 / pixel_)));
    std::array<BoxLine, 3> lines;
    int around = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const int width = i == 1 ? accent : 1;
        around += width;
        lines[i] = {.box = {.left = (left - around) * pixel_,
                            .top = (top - around) * pixel_,
                            .width = (right - left + 2 * around) * pixel_,
                            .height = (bottom - top + 2 * around) * pixel_},
                    .thickness = width * pixel_};
    }
    return lines;
}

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
