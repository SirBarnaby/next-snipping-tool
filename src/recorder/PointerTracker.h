#pragma once

#include "capture/Pointer.h"
#include "core/Rect.h"
#include "recorder/Pointer.h"

#include <memory>
#include <vector>

namespace snip::recorder {

// Turns the pointer on the screen into the pointer in a recording of one area.
class PointerTracker {
public:
    // `area` is in pixels of the screen's picture, as the pointer's corner is.
    explicit PointerTracker(const Rect& area) : area_(area) {}
    void moveTo(const Rect& area) noexcept { area_ = area; }

    // Without a shape if it is hidden or outside the area, so moving it there changes nothing.
    [[nodiscard]] PointerPlace placeOf(const capture::Pointer& pointer);

private:
    struct Known {
        std::shared_ptr<const capture::PointerShape> source;
        std::shared_ptr<const PointerShape> shape;  // null if it made no sense
    };
    [[nodiscard]] std::shared_ptr<const PointerShape> shapeOf(
        const std::shared_ptr<const capture::PointerShape>& source);

    Rect area_;
    // Windows sends the arrow again each time it comes back. As the same shape it needs no new
    // frame.
    std::vector<Known> known_;
};

}  // namespace snip::recorder
