#pragma once

#include "core/Rect.h"

#include <optional>

namespace snip {

// What the person holds while cropping: the whole frame, or a side or corner of it.
enum class CropGrip { Whole, Left, Right, Top, Bottom, TopLeft, TopRight, BottomLeft, BottomRight };

// The frame after it was dragged that far from where it was. It stays in the picture and never
// gets smaller than a few pixels, or than it was if that is even less.
[[nodiscard]] Rect draggedCrop(const Rect& from, CropGrip grip, int right, int down, const Rect& picture) noexcept;

// What a press there takes hold of. Sides and corners reach `reach` pixels in both directions, but
// on a small frame less far inwards, so that something is left to move it by.
[[nodiscard]] std::optional<CropGrip> gripAt(const Rect& frame, Point at, int reach) noexcept;

}  // namespace snip
