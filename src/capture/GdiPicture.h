#pragma once

#include "core/Image.h"
#include "core/Rect.h"

namespace snip::capture {

// Reads part of the desktop the old way. Slow, but it works when a duplication gives no picture.
// Windows kept out of pictures are left out here as well.
[[nodiscard]] Image readWithGdi(const Rect& area);

}  // namespace snip::capture
