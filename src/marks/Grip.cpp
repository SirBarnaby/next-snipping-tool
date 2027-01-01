#include "marks/Grip.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <utility>

namespace snip::marks {
namespace {

bool isOneOf(Grip grip, auto... grips) noexcept { return ((grip == grips) || ...); }
bool isLeft(Grip grip) noexcept { return isOneOf(grip, Grip::Left, Grip::TopLeft, Grip::BottomLeft); }
bool isRight(Grip grip) noexcept { return isOneOf(grip, Grip::Right, Grip::TopRight, Grip::BottomRight); }
bool isTop(Grip grip) noexcept { return isOneOf(grip, Grip::Top, Grip::TopLeft, Grip::TopRight); }
bool isBottom(Grip grip) noexcept { return isOneOf(grip, Grip::Bottom, Grip::BottomLeft, Grip::BottomRight); }
bool isCorner(Grip grip) noexcept { return (isLeft(grip) || isRight(grip)) && (isTop(grip) || isBottom(grip)); }

bool isStraight(const Mark& mark) noexcept {
    const auto* const shape = std::get_if<Shape>(&mark.what);
    return shape && isStraight(*shape);
}

Point placeOf(Grip grip, const Rect& frame) noexcept {
    const Point middle{frame.left + frame.width() / 2, frame.top + frame.height() / 2};
    return {isLeft(grip) ? frame.left : isRight(grip) ? frame.right : middle.x, isTop(grip) ? frame.top : isBottom(grip) ? frame.bottom : middle.y};
}

double distanceTo(const Spot& a, const Spot& b, double x, double y) noexcept {
    const double across = double{b.x} - a.x;
    const double down = double{b.y} - a.y;
    const double length = across * across + down * down;
    const double along = length > 0 ? std::clamp(((x - a.x) * across + (y - a.y) * down) / length, 0.0, 1.0) : 0;
    return std::hypot(a.x + along * across - x, a.y + along * down - y);
}

bool isInside(const Rect& frame, double x, double y, double reach) noexcept {
    return x >= frame.left - reach && x <= frame.right + reach && y >= frame.top - reach && y <= frame.bottom + reach;
}

bool isNearInk(const Ink& ink, double x, double y, double reach) {
    if (!ink.spots) {
        return false;
    }
    const double most = double{std::max(ink.pen.width, ink.pen.height)} / 2 + reach;
    std::optional<Spot> last;
    return std::ranges::any_of(*ink.spots, [&](const InkSpot& each) {
        const Spot spot = shifted(each, ink.shift);
        const Spot before = std::exchange(last, spot).value_or(spot);
        return distanceTo(before, spot, x, y) <= most;
    });
}

bool isNearShape(const Shape& shape, const Style& style, double x, double y, double reach) {
    const Rect frame = Rect::between(shape.from, shape.to);
    const double most = (isEffect(shape) ? 0 : style.width / 2.0) + reach;
    if (shape.kind == Shape::Kind::Ellipse) {
        const double halfWidth = std::max(frame.width() / 2.0, 0.5);
        const double halfHeight = std::max(frame.height() / 2.0, 0.5);
        const double across = x - (frame.left + halfWidth);
        const double down = y - (frame.top + halfHeight);
        const double ratio = std::hypot(across / halfWidth, down / halfHeight);  // 1 on the line
        const double away = ratio > 0 ? std::hypot(across, down) * std::abs(1 - 1 / ratio) : std::min(halfWidth, halfHeight);
        return away <= most || (style.fill && ratio <= 1);
    }
    if (((shape.kind == Shape::Kind::Box && style.fill) || shape.kind == Shape::Kind::Blur) && isInside(frame, x, y, most)) {
        return true;
    }
    const std::vector<Spot> line = lineOf(shape, style.width);
    for (std::size_t i = 1; i < line.size(); ++i) {
        if (distanceTo(line[i - 1], line[i], x, y) <= most) {
            return true;
        }
    }
    return false;
}

// The sides that go along. Whoever drags one over the other gets it from there on, turned around.
Rect stretched(const Rect& from, Grip grip, int right, int down) noexcept {
    return {from.left + (isLeft(grip) ? right : 0), from.top + (isTop(grip) ? down : 0), from.right + (isRight(grip) ? right : 0),
            from.bottom + (isBottom(grip) ? down : 0)};
}

// One pixel is left at least, or nobody could take it again.
void keepSize(Point& moves, const Point& stays, bool goesLeft, bool goesUp) noexcept {
    moves.x += moves.x == stays.x ? (goesLeft ? -1 : 1) : 0;
    moves.y += moves.y == stays.y ? (goesUp ? -1 : 1) : 0;
}

// The corner that is dragged and the one that stays.
std::pair<Point, Point> cornersOf(const Rect& frame, Grip grip) noexcept {
    return {{isLeft(grip) ? frame.left : frame.right, isTop(grip) ? frame.top : frame.bottom},
            {isLeft(grip) ? frame.right : frame.left, isTop(grip) ? frame.bottom : frame.top}};
}

void drag(Shape& shape, Grip grip, int right, int down, bool isEven) {
    if (grip == Grip::Start || grip == Grip::End) {
        Point& moves = grip == Grip::Start ? shape.from : shape.to;
        const Point stays = grip == Grip::Start ? shape.to : shape.from;
        const Point was = moves;
        moves = {moves.x + right, moves.y + down};
        moves = isEven ? evenLine(stays, moves) : moves;
        if (moves == stays) {
            keepSize(moves, stays, was.x < stays.x, was.y < stays.y);
        }
        return;
    }
    const Rect frame = stretched(Rect::between(shape.from, shape.to), grip, right, down);
    auto [moves, stays] = cornersOf(frame, grip);
    moves = isEven && isCorner(grip) ? evenBox(stays, moves) : moves;
    keepSize(moves, stays, isLeft(grip), isTop(grip));
    shape.from = stays;
    shape.to = moves;
}

void drag(Ink& ink, const Rect& frame, Grip grip, int right, int down, bool isEven) {
    static constexpr int Least = 2;  // or it couldn't be drawn out again
    const Rect next = stretched(frame, grip, right, down);
    const auto ratio = [](int now, int before) { return before > 0 ? std::max(now, Least) / static_cast<double>(before) : 1.0; };
    double across = ratio(next.width(), frame.width());
    double along = ratio(next.height(), frame.height());
    if (isEven && isCorner(grip)) {
        across = along = std::max(across, along);
    }
    // The side across from the one that is dragged stays where it is.
    const double stayX = isLeft(grip) ? frame.right : frame.left;
    const double stayY = isTop(grip) ? frame.bottom : frame.top;
    const auto scaled = [](float value, double by, double stays) { return static_cast<float>(stays + (value - stays) * by); };
    Shift& shift = ink.shift;
    shift = {.acrossX = static_cast<float>(shift.acrossX * across),
             .acrossY = static_cast<float>(shift.acrossY * along),
             .downX = static_cast<float>(shift.downX * across),
             .downY = static_cast<float>(shift.downY * along),
             .byX = scaled(shift.byX, across, stayX),
             .byY = scaled(shift.byY, along, stayY)};
}

void drag(Words& words, Style& style, Grip grip, int right, int down) {
    const Rect frame = frameOf(words);
    if (!isCorner(grip)) {
        const int by = isLeft(grip) ? -right : right;
        const int before = words.taken.width;
        words.room = std::max(style.width, before + by);
        words.at.x = isLeft(grip) ? frame.right - words.room : words.at.x;
        return;
    }
    const int tall = std::max(1, frame.height());
    const double wanted = static_cast<double>(style.width) * std::max(1, tall + (isTop(grip) ? -down : down)) / tall;
    const int size = std::clamp(static_cast<int>(std::lround(wanted)), SmallestFont, LargestFont);
    const auto scaled = [by = static_cast<double>(size) / style.width](int value) { return static_cast<int>(std::lround(value * by)); };
    style.width = size;
    words.room = std::max(1, scaled(words.room));
    words.taken = {scaled(words.taken.width), scaled(words.taken.height)};
    words.at = {isLeft(grip) ? frame.right - words.taken.width : frame.left, isTop(grip) ? frame.bottom - words.taken.height : frame.top};
}

// Its frame in another size. Nothing is turned around, and one pixel is left at least.
void resize(Photo& photo, Grip grip, double wide, double tall) noexcept {
    const auto pixels = [](double length) { return std::max(1, static_cast<int>(std::lround(length))); };
    const Rect was = photo.place;
    photo.place.left = isLeft(grip) ? was.right - pixels(wide) : was.left;
    photo.place.right = photo.place.left + pixels(wide);
    photo.place.top = isTop(grip) ? was.bottom - pixels(tall) : was.top;
    photo.place.bottom = photo.place.top + pixels(tall);
}

void drag(Photo& photo, Grip grip, int right, int down, bool isFree) noexcept {
    const Rect& was = photo.place;
    const Rect next = stretched(was, grip, right, down);
    if (!isCorner(grip) || isFree) {
        resize(photo, grip, next.width(), next.height());
        return;
    }
    // As far as the pointer has gone along the line between the two corners.
    const double wide = was.width();
    const double tall = was.height();
    const double by = (next.width() * wide + next.height() * tall) / (wide * wide + tall * tall);
    resize(photo, grip, wide * by, tall * by);
}

}  // namespace

std::vector<Handle> handlesOf(const Mark& mark) {
    using enum Grip;
    if (isStraight(mark)) {
        const Shape& line = std::get<Shape>(mark.what);
        return {{Start, line.from}, {End, line.to}};
    }
    static constexpr std::array All = {TopLeft, TopRight, BottomLeft, BottomRight, Left, Right, Top, Bottom};
    const std::size_t count = std::holds_alternative<Step>(mark.what) ? 4 : std::holds_alternative<Words>(mark.what) ? 6 : 8;
    const Rect frame = frameOf(mark);
    std::vector<Handle> handles;
    for (std::size_t i = 0; i < count; ++i) {
        handles.push_back({All[i], placeOf(All[i], frame)});
    }
    return handles;
}

Mark sized(const Mark& mark, int width, int height) {
    const Rect frame = frameOf(mark);
    const int wide = std::max(width, 0);
    const int tall = std::max(height, 0);
    if (isStraight(mark)) {
        Mark line = mark;
        Shape& shape = std::get<Shape>(line.what);
        const auto fit = [](int& from, int& to, int length) { (to < from ? from : to) = std::min(from, to) + length; };
        Shape next = shape;
        fit(next.from.x, next.to.x, wide);
        fit(next.from.y, next.to.y, tall);
        shape = isFlat(next) ? shape : next;
        return line;
    }
    if (std::holds_alternative<Photo>(mark.what)) {
        Mark other = mark;
        const double by = wide != frame.width() ? static_cast<double>(wide) / frame.width() : static_cast<double>(tall) / frame.height();
        resize(std::get<Photo>(other.what), Grip::BottomRight, frame.width() * by, frame.height() * by);
        return other;
    }
    const Mark wider = dragged(mark, Grip::Right, wide - frame.width(), 0);
    return dragged(wider, Grip::Bottom, 0, tall - frame.height());
}

std::optional<Grip> handleAt(const Mark& mark, double x, double y, double reach) {
    std::optional<Grip> nearest;
    double least = std::numeric_limits<double>::max();
    for (const auto& [grip, at] : handlesOf(mark)) {
        const double away = std::max(std::abs(x - at.x), std::abs(y - at.y));
        if (away <= reach && away < least) {
            least = away;
            nearest = grip;
        }
    }
    return nearest;
}

bool isNear(const Mark& mark, double x, double y, double reach) {
    if (const auto* const ink = std::get_if<Ink>(&mark.what)) {
        return isNearInk(*ink, x, y, reach);
    }
    if (const auto* const shape = std::get_if<Shape>(&mark.what)) {
        return isNearShape(*shape, mark.style, x, y, reach);
    }
    return isInside(frameOf(mark), x, y, reach);
}

Mark dragged(const Mark& from, Grip grip, int right, int down, bool isEven) {
    if (grip == Grip::Whole) {
        const bool isAcross = std::abs(right) >= std::abs(down);
        return isEven ? moved(from, isAcross ? right : 0, isAcross ? 0 : down) : moved(from, right, down);
    }
    Mark mark = from;
    if (auto* const shape = std::get_if<Shape>(&mark.what)) {
        drag(*shape, grip, right, down, isEven);
    } else if (auto* const ink = std::get_if<Ink>(&mark.what)) {
        drag(*ink, frameOf(from), grip, right, down, isEven);
    } else if (auto* const words = std::get_if<Words>(&mark.what)) {
        drag(*words, mark.style, grip, right, down);
    } else if (auto* const photo = std::get_if<Photo>(&mark.what)) {
        drag(*photo, grip, right, down, isEven);
    } else {
        const int outwards = std::max(isLeft(grip) ? -right : right, isTop(grip) ? -down : down);
        const int reach = std::max(1, reachOfStep(mark.style));
        mark.style.width = std::clamp(from.style.width * std::max(1, reach + outwards) / reach, SmallestFont, LargestFont);
    }
    return mark;
}

}  // namespace snip::marks
