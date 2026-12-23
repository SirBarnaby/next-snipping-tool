#include "recorder/editor/Places.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace snip::recorder::editor {

PicturePlace::PicturePlace(const View& view, double roomWidth, double roomHeight, double pixel) : crop_(view.crop) {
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

std::optional<CropGrip> gripAt(const Box& frame, double x, double y, double reach) noexcept {
    const double right = frame.left + frame.width;
    const double bottom = frame.top + frame.height;
    if (x < frame.left - reach || x > right + reach || y < frame.top - reach || y > bottom + reach) {
        return std::nullopt;
    }
    // The closer of two edges, as they can be closer together than the reach. Between them there
    // is always something left to move the frame by.
    const auto near = [reach](double place, double start, double end) {
        const double inside = std::min(reach, (end - start) / 4);
        if (place < start + inside) {
            return -1;
        }
        return place > end - inside ? 1 : 0;
    };
    const int across = near(x, frame.left, right);
    const int along = near(y, frame.top, bottom);
    using enum CropGrip;
    constexpr CropGrip Grips[3][3] = {{TopLeft, Top, TopRight}, {Left, Whole, Right}, {BottomLeft, Bottom, BottomRight}};
    return Grips[along + 1][across + 1];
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
    constexpr double Fastest = 60;  // edges in a second
    const double fromLeft = std::clamp((Edge - x) / Edge, 0.0, 2.0);
    const double fromRight = std::clamp((x - (width - Edge)) / Edge, 0.0, 2.0);
    return (fromRight * fromRight - fromLeft * fromLeft) * Edge * Fastest / 4;
}

}  // namespace snip::recorder::editor
