#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "marks/Mark.h"

namespace snip::editing {

// A picture that the person adds to the one that is being edited, in the middle of it. It has its own size, or a
// smaller one if there is no room for that.
[[nodiscard]] marks::Mark addedPicture(Image picture, const Rect& on);

}  // namespace snip::editing
