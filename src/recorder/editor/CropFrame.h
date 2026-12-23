#pragma once

#include "recorder/Area.h"

#include <cstdint>

namespace snip::recorder::editor {

// What the person holds while cropping: the whole frame, or a side or corner of it.
enum class CropGrip { Whole, Left, Right, Top, Bottom, TopLeft, TopRight, BottomLeft, BottomRight };

struct Extent {
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    friend bool operator==(const Extent&, const Extent&) = default;
};

// The frame after it was dragged that far from where it was. It stays in the picture and never
// gets smaller than a few pixels, or than it was if that is even less.
[[nodiscard]] Area draggedCrop(const Area& from, CropGrip grip, int right, int down, Extent picture) noexcept;

}  // namespace snip::recorder::editor
