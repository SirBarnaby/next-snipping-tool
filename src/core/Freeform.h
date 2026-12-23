#pragma once

#include "core/Image.h"
#include "core/Rect.h"

#include <span>

namespace snip {

// Cuts out what lies inside a line that was drawn by hand. The line closes itself. Outside it
// the picture is see-through, and its edge is smooth.
//
// `picture` shows `area` of the desktop, and the line is on the desktop too.
[[nodiscard]] Image cutOut(const Image& picture, const Rect& area, std::span<const Point> line);

}  // namespace snip
