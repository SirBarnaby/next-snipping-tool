#include "recorder/PointerTracker.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace snip::recorder {
namespace {

// Enough for the pictures of an animated pointer and the usual shapes around it.
constexpr std::size_t MostKnown = 64;

bool looksLike(const capture::PointerShape& a, const capture::PointerShape& b) {
    return a.kind == b.kind && a.width == b.width && a.height == b.height && a.stride == b.stride &&
           a.bytes == b.bytes;
}

PointerShape convert(const capture::PointerShape& shape) {
    using Kind = capture::PointerShape::Kind;
    switch (shape.kind) {
        case Kind::MaskedColor:
            return PointerShape::fromMaskedColor(shape.width, shape.height, shape.bytes, shape.stride);
        case Kind::Monochrome:
            return PointerShape::fromMonochrome(shape.width, shape.height, shape.bytes, shape.stride);
        case Kind::Color:
            break;
    }
    return PointerShape::fromColor(shape.width, shape.height, shape.bytes, shape.stride);
}

}  // namespace

PointerPlace PointerTracker::placeOf(const capture::Pointer& pointer) {
    if (!pointer.visible || !pointer.shape) {
        return {};
    }
    const auto shape = shapeOf(pointer.shape);
    if (!shape) {
        return {};
    }
    const Rect covered{pointer.corner.x, pointer.corner.y,
                       pointer.corner.x + static_cast<std::int32_t>(shape->width()),
                       pointer.corner.y + static_cast<std::int32_t>(shape->height())};
    if (covered.intersected(area_).empty()) {
        return {};
    }
    return {.shape = shape, .left = pointer.corner.x - area_.left, .top = pointer.corner.y - area_.top};
}

std::shared_ptr<const PointerShape> PointerTracker::shapeOf(
    const std::shared_ptr<const capture::PointerShape>& source) {
    const auto same = std::ranges::find_if(known_, [&](const Known& known) {
        return known.source == source || looksLike(*known.source, *source);
    });
    if (same != known_.end()) {
        same->source = source;  // so that it is found at once next time
        return same->shape;
    }
    if (known_.size() == MostKnown) {
        known_.erase(known_.begin());
    }
    Known added{.source = source, .shape = nullptr};
    try {
        added.shape = std::make_shared<const PointerShape>(convert(*source));
    } catch (const std::invalid_argument&) {
        // Fewer bytes than its size says. The recording goes on without a pointer.
        added.shape = nullptr;
    }
    return known_.emplace_back(std::move(added)).shape;
}

}  // namespace snip::recorder
