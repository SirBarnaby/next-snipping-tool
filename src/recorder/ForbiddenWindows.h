#pragma once

#include "core/Rect.h"

namespace snip::recorder {

// Whether a window that can be seen in this area of the desktop doesn't allow recording. It comes
// out black. Asks Windows about every window, which takes about a millisecond.
[[nodiscard]] bool hasForbiddenWindow(const Rect& area);

}  // namespace snip::recorder
