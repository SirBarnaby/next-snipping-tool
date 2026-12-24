#pragma once

#include "capture/Pointer.h"
#include "core/Image.h"
#include "core/Rect.h"

namespace snip::capture {

// Reads part of the desktop the old way. Slow, but it works when a duplication gives no picture.
// Windows kept out of pictures are left out here as well.
[[nodiscard]] Image readWithGdi(const Rect& area);
// The mouse pointer on this screen, for the same case.
[[nodiscard]] Pointer pointerWithGdi(const Rect& screen);

}  // namespace snip::capture
