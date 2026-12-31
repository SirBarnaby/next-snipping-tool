#pragma once

#include "core/Rect.h"
#include "editing/Framing.h"
#include "marks/Mark.h"

#include <cstdint>
#include <span>
#include <vector>

namespace snip::draw {

using editing::Area;
using editing::Extent;
using marks::MarkId;

// A plain line around the finished snip.
struct Border {
    static constexpr std::int32_t Widest = 50;

    std::int32_t width = 0;  // 0 for none
    std::uint32_t color = 0;

    friend bool operator==(const Border&, const Border&) = default;
};

// What was done to a snip, at one moment. The snip itself never changes.
struct Sheet {
    marks::Marks marks;          // from the back to the front. What dims the rest lies behind all others
    editing::Framing framing;    // the part that stays, and how large that becomes, of the snip as it is turned
    int turns = 0;               // to the right, by a quarter each
    Border border;

    friend bool operator==(const Sheet&, const Sheet&) = default;
};

// Of a picture that is turned so many times.
[[nodiscard]] Extent turnedSize(Extent picture, int turns) noexcept;
// The same place on it then.
[[nodiscard]] Rect turnedPlace(Rect place, Extent picture, int turns) noexcept;
// With its border.
[[nodiscard]] Extent finishedSize(const Sheet& sheet) noexcept;

// ---- What shows ----

[[nodiscard]] std::vector<Rect> blurredPlaces(std::span<const marks::Mark> marks);
// Whether a blur lies over the mark there.
[[nodiscard]] bool isCovered(const Sheet& sheet, MarkId id, double x, double y);

// ---- Changes ----

// They are new, or take the place of those with their numbers. All that dim the rest do it as much as these.
void put(Sheet& sheet, const marks::Marks& marks);
void remove(Sheet& sheet, std::span<const MarkId> ids);
// Before or behind everything else. Among each other they stay as they are.
void reorder(Sheet& sheet, std::span<const MarkId> ids, bool toFront);
// Everything once more to the right. `picture` is how large the snip was before that.
void turn(Sheet& sheet, Extent picture);

}  // namespace snip::draw
