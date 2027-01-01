#include "marks/Mark.h"

#include "theme/AccentLine.h"
#include "theme/Look.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <utility>

namespace snip::marks {
namespace {

std::vector<Spot> arrow(Point from, Point to, double width) {
    const double across = to.x - from.x;
    const double down = to.y - from.y;
    const double length = std::hypot(across, down);
    const double head = std::min(std::max(12.0, 5 * width), length * 0.6);
    constexpr double Angle = std::numbers::pi / 6;
    const double back = std::atan2(-down, -across);
    const auto side = [&](double turn) {
        return Spot{static_cast<float>(to.x + head * std::cos(back + turn)), static_cast<float>(to.y + head * std::sin(back + turn))};
    };
    const Spot tip{static_cast<float>(to.x), static_cast<float>(to.y)};
    return {{static_cast<float>(from.x), static_cast<float>(from.y)}, tip, side(Angle), tip, side(-Angle)};
}

std::vector<Spot> box(Point from, Point to) {
    const auto spot = [](int x, int y) { return Spot{static_cast<float>(x), static_cast<float>(y)}; };
    return {spot(from.x, from.y), spot(to.x, from.y), spot(to.x, to.y), spot(from.x, to.y), spot(from.x, from.y)};
}

Rect frameOf(const Ink& ink) {
    if (!ink.spots || ink.spots->empty()) {
        return {};
    }
    constexpr float Far = std::numeric_limits<float>::max();
    float left = Far;
    float top = Far;
    float right = -Far;
    float bottom = -Far;
    for (const InkSpot& each : *ink.spots) {
        const Spot spot = shifted(each, ink.shift);
        left = std::min(left, spot.x);
        top = std::min(top, spot.y);
        right = std::max(right, spot.x);
        bottom = std::max(bottom, spot.y);
    }
    const auto edge = [](float place) { return static_cast<int>(place); };
    return {edge(std::floor(left)), edge(std::floor(top)), edge(std::ceil(right)), edge(std::ceil(bottom))};
}

}  // namespace

Spot shifted(const InkSpot& spot, const Shift& shift) noexcept {
    return {spot.x * shift.acrossX + spot.y * shift.downX + shift.byX, spot.x * shift.acrossY + spot.y * shift.downY + shift.byY};
}

std::vector<Spot> lineOf(const Shape& shape, double width) {
    if (isFlat(shape) || shape.kind == Shape::Kind::Ellipse) {
        return {};
    }
    switch (shape.kind) {
        case Shape::Kind::Arrow: return arrow(shape.from, shape.to, width);
        case Shape::Kind::Box:
        case Shape::Kind::Blur:
        case Shape::Kind::Dim: return box(shape.from, shape.to);
        default:
            return {{static_cast<float>(shape.from.x), static_cast<float>(shape.from.y)}, {static_cast<float>(shape.to.x), static_cast<float>(shape.to.y)}};
    }
}

Point evenLine(Point from, Point to) noexcept {
    const double across = to.x - from.x;
    const double down = to.y - from.y;
    constexpr double Eighth = std::numbers::pi / 4;
    const double angle = std::round(std::atan2(down, across) / Eighth) * Eighth;
    const double length = across * std::cos(angle) + down * std::sin(angle);
    return {from.x + static_cast<int>(std::lround(length * std::cos(angle))), from.y + static_cast<int>(std::lround(length * std::sin(angle)))};
}

Point evenBox(Point from, Point to) noexcept {
    const int side = std::max(std::abs(to.x - from.x), std::abs(to.y - from.y));
    return {from.x + (to.x < from.x ? -side : side), from.y + (to.y < from.y ? -side : side)};
}

// Room for two digits.
int reachOfStep(const Style& style) noexcept { return std::max(4, style.width * 9 / 10); }

std::uint32_t numberColor(const Style& style) noexcept {
    constexpr look::Color White = look::rgb(0xFFFFFF);
    constexpr double Readable = 3;  // for large letters
    return look::contrast(White, look::rgb(style.color)) >= Readable ? 0xFFFFFF : 0x000000;
}

int numberFont(const Step& step, const Style& style) noexcept { return std::max(1, step.number < 100 ? style.width : style.width * 2 / 3); }

float roundness(const Style& style, const Rect& place) noexcept {
    return std::min(static_cast<float>(style.corner), static_cast<float>(std::min(place.width(), place.height())) / 2);
}

int besideWords(const Style& style) noexcept { return style.width / 4; }

Ink inkOf(std::vector<InkSpot> spots, const Pen& pen, const Shift& shift) {
    Ink ink{.spots = nullptr, .pen = pen, .shift = shift};
    ink.spots = std::make_shared<const std::vector<InkSpot>>(std::move(spots));
    return ink;
}

Rect frameOf(const Words& words) noexcept { return {words.at.x, words.at.y, words.at.x + words.taken.width, words.at.y + words.taken.height}; }

Upright uprightOf(const Photo& photo) noexcept {
    const Rect& place = photo.place;
    Upright upright{.middle = {static_cast<float>(place.left + place.right) / 2, static_cast<float>(place.top + place.bottom) / 2},
                    .width = static_cast<float>(place.width()),
                    .height = static_cast<float>(place.height())};
    if (photo.turns % 2 != 0) {
        std::swap(upright.width, upright.height);
    }
    return upright;
}

Rect frameOf(const Mark& mark) {
    if (const auto* const ink = std::get_if<Ink>(&mark.what)) {
        return frameOf(*ink);
    }
    if (const auto* const shape = std::get_if<Shape>(&mark.what)) {
        return Rect::between(shape->from, shape->to);
    }
    if (const auto* const words = std::get_if<Words>(&mark.what)) {
        return frameOf(*words);
    }
    if (const auto* const photo = std::get_if<Photo>(&mark.what)) {
        return photo->place;
    }
    const Step& step = std::get<Step>(mark.what);
    const int reach = reachOfStep(mark.style);
    return {step.at.x - reach, step.at.y - reach, step.at.x + reach, step.at.y + reach};
}

Rect touchedBy(const Mark& mark) {
    const Style& style = mark.style;
    Rect all = frameOf(mark);
    if (const auto* const shape = std::get_if<Shape>(&mark.what)) {
        if (isEffect(*shape)) {
            return all;
        }
        for (const Spot& spot : lineOf(*shape, style.width)) {  // the head of an arrow is wider
            const Point at{static_cast<int>(spot.x), static_cast<int>(spot.y)};
            all = {std::min(all.left, at.x), std::min(all.top, at.y), std::max(all.right, at.x), std::max(all.bottom, at.y)};
        }
        return all.grown(style.width + 2);
    }
    if (const auto* const ink = std::get_if<Ink>(&mark.what)) {
        return all.grown(static_cast<int>(std::max(ink->pen.width, ink->pen.height)) / 2 + 2);
    }
    if (std::holds_alternative<Photo>(mark.what)) {
        return all;
    }
    // Some letters reach over their own place, such as a j to the left.
    return all.grown(std::holds_alternative<Words>(mark.what) ? style.width / 4 + 1 : 1);
}

std::vector<MarkId> idsOf(const Marks& marks) {
    std::vector<MarkId> ids(marks.size());
    std::ranges::transform(marks, ids.begin(), &Mark::id);
    return ids;
}

namespace {

bool isOf(const Mark& mark, Shape::Kind kind) noexcept {
    const auto* const shape = std::get_if<Shape>(&mark.what);
    return shape && shape->kind == kind;
}

}  // namespace

bool isBlur(const Mark& mark) noexcept { return isOf(mark, Shape::Kind::Blur); }

bool isDim(const Mark& mark) noexcept { return isOf(mark, Shape::Kind::Dim); }

Mark turned(Mark mark, int heightOfPicture) {
    const auto turn = [heightOfPicture](Point& at) { at = {heightOfPicture - at.y, at.x}; };
    if (auto* const ink = std::get_if<Ink>(&mark.what)) {
        const auto height = static_cast<float>(heightOfPicture);
        const Shift was = ink->shift;
        ink->shift = {.acrossX = -was.acrossY, .acrossY = was.acrossX, .downX = -was.downY, .downY = was.downX, .byX = height - was.byY, .byY = was.byX};
        const Pen::Tilt tip = ink->pen.tilt;
        ink->pen.tilt = {.across1 = -tip.across2, .across2 = tip.across1, .down1 = -tip.down2, .down2 = tip.down1};
    } else if (auto* const shape = std::get_if<Shape>(&mark.what)) {
        turn(shape->from);
        turn(shape->to);
    } else if (auto* const words = std::get_if<Words>(&mark.what)) {
        Point middle{words->at.x + words->taken.width / 2, words->at.y + words->taken.height / 2};
        turn(middle);
        words->at = {middle.x - words->taken.width / 2, middle.y - words->taken.height / 2};
    } else if (auto* const photo = std::get_if<Photo>(&mark.what)) {
        const Rect was = photo->place;
        photo->place = {heightOfPicture - was.bottom, was.left, heightOfPicture - was.top, was.right};
        photo->turns = (photo->turns + 1) % 4;
    } else {
        turn(std::get<Step>(mark.what).at);
    }
    return mark;
}

Mark moved(Mark mark, int right, int down) {
    const auto move = [&](Point& at) { at = {at.x + right, at.y + down}; };
    if (auto* const ink = std::get_if<Ink>(&mark.what)) {
        ink->shift.byX += static_cast<float>(right);
        ink->shift.byY += static_cast<float>(down);
    } else if (auto* const shape = std::get_if<Shape>(&mark.what)) {
        move(shape->from);
        move(shape->to);
    } else if (auto* const words = std::get_if<Words>(&mark.what)) {
        move(words->at);
    } else if (auto* const photo = std::get_if<Photo>(&mark.what)) {
        photo->place = photo->place.moved(right, down);
    } else {
        move(std::get<Step>(mark.what).at);
    }
    return mark;
}

}  // namespace snip::marks
