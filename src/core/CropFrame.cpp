#include "core/CropFrame.h"

#include <algorithm>
#include <cstdlib>

namespace snip {

namespace {

constexpr int Smallest = 8;

// One direction of the frame.
struct Span {
    int start;
    int end;
};

Span dragged(Span from, bool movesStart, bool movesEnd, int by, Span limit) noexcept {
    if (movesStart && movesEnd) {
        by = std::clamp(by, limit.start - from.start, limit.end - from.end);
        return {from.start + by, from.end + by};
    }
    const int least = std::min(Smallest, from.end - from.start);
    if (movesStart) {
        from.start = std::clamp(from.start + by, limit.start, from.end - least);
    } else if (movesEnd) {
        from.end = std::clamp(from.end + by, from.start + least, limit.end);
    }
    return from;
}

}  // namespace

Rect draggedCrop(const Rect& from, CropGrip grip, int right, int down, const Rect& picture) noexcept {
    const auto isOneOf = [grip](auto... grips) { return ((grip == grips) || ...); };
    using enum CropGrip;
    const Span across = dragged({from.left, from.right}, isOneOf(Whole, Left, TopLeft, BottomLeft),
                                isOneOf(Whole, Right, TopRight, BottomRight), right, {picture.left, picture.right});
    const Span along = dragged({from.top, from.bottom}, isOneOf(Whole, Top, TopLeft, TopRight),
                               isOneOf(Whole, Bottom, BottomLeft, BottomRight), down, {picture.top, picture.bottom});
    return {across.start, along.start, across.end, along.end};
}

std::optional<CropGrip> gripAt(const Rect& frame, Point at, int reach) noexcept {
    const Rect around{frame.left - reach, frame.top - reach, frame.right + reach, frame.bottom + reach};
    if (!around.contains(at)) {
        return std::nullopt;
    }
    // On a small frame both sides are in reach, and then the nearer one counts.
    const bool leftIsNearer = std::abs(at.x - frame.left) < std::abs(at.x - frame.right);
    const bool topIsNearer = std::abs(at.y - frame.top) < std::abs(at.y - frame.bottom);
    const auto isAt = [reach](int inwards, int length) { return inwards <= std::min(reach, length / 4); };
    const bool atSide = isAt(leftIsNearer ? at.x - frame.left : frame.right - at.x, frame.width());
    const bool atEnd = isAt(topIsNearer ? at.y - frame.top : frame.bottom - at.y, frame.height());
    if (atSide && atEnd) {
        return leftIsNearer ? (topIsNearer ? CropGrip::TopLeft : CropGrip::BottomLeft)
                            : (topIsNearer ? CropGrip::TopRight : CropGrip::BottomRight);
    }
    if (atSide) {
        return leftIsNearer ? CropGrip::Left : CropGrip::Right;
    }
    if (atEnd) {
        return topIsNearer ? CropGrip::Top : CropGrip::Bottom;
    }
    return CropGrip::Whole;
}

}  // namespace snip
