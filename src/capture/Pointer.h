#pragma once

#include "core/Rect.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace snip::capture {

// What the mouse pointer looks like, as Windows describes it. Pictures of the screen don't have the
// pointer in them, unless they say so (see ScreenPicture::hasPointer).
struct PointerShape {
    enum class Kind {
        Color,        // BGRA with alpha, not multiplied by it
        MaskedColor,  // BGRA; alpha 0 covers the picture, anything else changes it
        Monochrome,   // one bit for each pixel: `height` rows that keep, then as many that invert
    };
    Kind kind = Kind::Color;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::size_t stride = 0;  // length of a row in bytes
    Point hotspot;           // the pixel that points
    std::vector<std::byte> bytes;

    friend bool operator==(const PointerShape&, const PointerShape&) = default;
};

struct Pointer {
    std::shared_ptr<const PointerShape> shape;  // null until Windows has told it
    Point corner;                               // its upper left, in pixels of the screen
    bool visible = false;                       // and on this screen

    friend bool operator==(const Pointer&, const Pointer&) = default;
};

}  // namespace snip::capture
