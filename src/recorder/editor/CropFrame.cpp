#include "recorder/editor/CropFrame.h"

#include <algorithm>

namespace snip::recorder::editor {
namespace {

constexpr std::int64_t Smallest = 8;

// One direction of the frame.
struct Span {
    std::int64_t start;
    std::int64_t end;
};

Span dragged(Span from, bool movesStart, bool movesEnd, std::int64_t by, std::int64_t limit) {
    if (movesStart && movesEnd) {
        by = std::clamp(by, -from.start, limit - from.end);
        return {from.start + by, from.end + by};
    }
    const std::int64_t least = std::min(Smallest, from.end - from.start);
    if (movesStart) {
        from.start = std::clamp<std::int64_t>(from.start + by, 0, from.end - least);
    } else if (movesEnd) {
        from.end = std::clamp(from.end + by, from.start + least, limit);
    }
    return from;
}

}  // namespace

Area draggedCrop(const Area& from, CropGrip grip, int right, int down, Extent picture) noexcept {
    const auto isOneOf = [grip](auto... grips) { return ((grip == grips) || ...); };
    using enum CropGrip;
    const Span across = dragged({from.left, from.right}, isOneOf(Whole, Left, TopLeft, BottomLeft),
                                isOneOf(Whole, Right, TopRight, BottomRight), right, picture.width);
    const Span along = dragged({from.top, from.bottom}, isOneOf(Whole, Top, TopLeft, TopRight),
                               isOneOf(Whole, Bottom, BottomLeft, BottomRight), down, picture.height);
    return {.left = static_cast<std::uint32_t>(across.start),
            .top = static_cast<std::uint32_t>(along.start),
            .right = static_cast<std::uint32_t>(across.end),
            .bottom = static_cast<std::uint32_t>(along.end)};
}

}  // namespace snip::recorder::editor
