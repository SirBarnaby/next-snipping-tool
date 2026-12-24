#pragma once

#include "capture/Pointer.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "win/Clock.h"

#include <windows.h>

namespace snip::capture {

// Reads part of the desktop the old way. Slow, but it works when a duplication gives no picture. The
// mouse pointer is never in it, and windows kept out of pictures are left out here as well. Throws
// ScreenTaken while the PC is locked or Windows asks for an administrator.
[[nodiscard]] Image readWithGdi(const Rect& area);
// The mouse pointer on this screen, for the same case.
[[nodiscard]] Pointer pointerWithGdi(const Rect& screen);

// The same for whoever asks again and again. A pointer that still looks the same keeps its shape, as the
// same object.
class GdiPointer {
public:
    [[nodiscard]] Pointer operator()(const Rect& screen, bool withShape = true);

private:
    HCURSOR known_ = nullptr;
    Time readAt_{};
    std::shared_ptr<const PointerShape> shape_;
};

}  // namespace snip::capture
