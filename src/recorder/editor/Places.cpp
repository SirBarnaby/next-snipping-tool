#include "recorder/editor/Places.h"

#include "theme/Look.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <utility>

namespace snip::recorder::editor {

namespace {

// Where the picture begins, in one direction. In the middle if all of it has room, and otherwise so that it
// leaves no room empty.
double placed(double room, double length, double middle, double pixel) {
    if (length <= room) {
        return std::floor((room - length) / 2 / pixel) * pixel;
    }
    return std::round(std::clamp(room / 2 - middle * length, room - length, 0.0) / pixel) * pixel;
}

}  // namespace

PicturePlace::PicturePlace(const View& view, double roomWidth, double roomHeight, double pixel, const Zoom& zoom)
    : crop_(view.crop), size_{.width = view.width(), .height = view.height()}, pixel_(pixel), room_{.width = roomWidth, .height = roomHeight}, zoom_(zoom) {
    const double fit = std::min({1.0, roomWidth / pixel / size_.width, roomHeight / pixel / size_.height});
    const double times = zoom.percent == Zoom::Fit ? std::max(fit, 0.0) : zoom.percent / 100.0;
    const auto shown = [times](std::uint32_t length) {
        return static_cast<std::uint32_t>(std::max(1.0, std::floor(length * times + 1e-6)));
    };
    pixels_ = {.width = shown(size_.width), .height = shown(size_.height)};
    made_ = times > 1 ? size_ : pixels_;
    const double width = pixels_.width * pixel;
    const double height = pixels_.height * pixel;
    box_ = {.left = placed(roomWidth, width, (zoom.middle.x - crop_.left) / crop_.width(), pixel),
            .top = placed(roomHeight, height, (zoom.middle.y - crop_.top) / crop_.height(), pixel),
            .width = width,
            .height = height};
    if (zoom.percent == Zoom::Fit) {
        box_.left = std::max(box_.left, 0.0);  // while there is no room at all
        box_.top = std::max(box_.top, 0.0);
    }
}

std::uint32_t PicturePlace::percent() const noexcept {
    return zoom_.percent != Zoom::Fit ? zoom_.percent : std::max((pixels_.width * 100 + size_.width / 2) / size_.width, 1U);
}

PicturePlace::Part PicturePlace::inView(double around) const noexcept {
    const double step = pixel_ * times();
    const auto cut = [&](double start, double room, std::uint32_t length) {
        const double first = std::clamp(std::floor((-around - start) / step), 0.0, length - 1.0);
        const double end = std::clamp(std::ceil((room + around - start) / step), first + 1, static_cast<double>(length));
        return std::pair(static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(end));
    };
    const auto [left, right] = cut(box_.left, room_.width, made_.width);
    const auto [top, bottom] = cut(box_.top, room_.height, made_.height);
    const Area area{.left = left, .top = top, .right = right, .bottom = bottom};
    return {.area = area,
            .box = {.left = box_.left + left * step, .top = box_.top + top * step, .width = area.width() * step, .height = area.height() * step}};
}

std::uint32_t PicturePlace::nextPercent(bool isLarger) const noexcept {
    const std::uint32_t now = percent();
    if (isLarger) {
        const auto next = std::ranges::upper_bound(Zoom::Steps, now);
        return next == Zoom::Steps.end() ? Zoom::Steps.back() : *next;
    }
    const auto next = std::ranges::lower_bound(Zoom::Steps, now);
    return next == Zoom::Steps.begin() ? Zoom::Steps.front() : *std::prev(next);
}

Zoom PicturePlace::zoomedAt(double x, double y, std::uint32_t percent) const noexcept {
    const Mask::Point at = toRecorded(x, y);
    // How much of the recorded picture a unit of the window will be.
    const double across = crop_.width() / (size_.width * percent / 100.0 * pixel_);
    const double along = crop_.height() / (size_.height * percent / 100.0 * pixel_);
    return {.percent = percent, .middle = {.x = at.x + (room_.width / 2 - x) * across, .y = at.y + (room_.height / 2 - y) * along}};
}

Zoom PicturePlace::moved(double right, double down) const noexcept {
    const Mask::Point now = middle();
    return {.percent = percent(), .middle = {.x = now.x - right * crop_.width() / box_.width, .y = now.y - down * crop_.height() / box_.height}};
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
