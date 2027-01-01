#pragma once

#include "marks/Mark.h"

#include <optional>
#include <vector>

// How a mark is taken hold of.
namespace snip::marks {

// All of it, a side or a corner of its frame, or an end of a line.
enum class Grip : std::uint8_t { Whole, Left, Right, Top, Bottom, TopLeft, TopRight, BottomLeft, BottomRight, Start, End };

struct Handle {
    Grip grip = Grip::Whole;
    Point at;

    friend bool operator==(const Handle&, const Handle&) = default;
};

// Where it can be taken to change its shape. Words get larger at their corners, and break elsewhere when a
// side is moved. Another picture keeps its proportions at the corners, and is stretched at the sides.
[[nodiscard]] std::vector<Handle> handlesOf(const Mark& mark);

// The nearest one within reach.
[[nodiscard]] std::optional<Grip> handleAt(const Mark& mark, double x, double y, double reach);

// Whether a click there means it. Inside an empty box there is nothing.
[[nodiscard]] bool isNear(const Mark& mark, double x, double y, double reach);

// As it is after that part was dragged so far, from how it was before. With `isEven` a line goes in one of
// eight directions, a box and an ellipse get equal sides, a line by hand keeps its proportions, another
// picture doesn't have to, and everything moves straight.
[[nodiscard]] Mark dragged(const Mark& from, Grip grip, int right, int down, bool isEven = false);

// With a frame of another size, whose upper left corner stays. Only the width of words can be chosen, which is
// where they break, and numbers have no other size than that of their font. Another picture keeps its proportions, so
// only the one that is new counts.
[[nodiscard]] Mark sized(const Mark& mark, int width, int height);

inline constexpr int SmallestFont = 6;
inline constexpr int LargestFont = 400;

}  // namespace snip::marks
