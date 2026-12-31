#pragma once

#include "core/Image.h"
#include "draw/Sheet.h"

#include <cstdint>
#include <span>

// What becomes of the picture itself, apart from the marks on it.
namespace snip::draw {

// So many quarters to the right.
[[nodiscard]] Image turnedPicture(const Image& picture, int turns);
// The bright places stay as they are, and everything else inside `part` gets darker by so many percent.
void dimAround(Image& picture, std::span<const Rect> bright, const Rect& part, int percent);
// A part of it in another size. Colors have to be multiplied by their alpha if it isn't opaque.
[[nodiscard]] Image partOf(const Image& picture, const Area& part, Extent size, bool isOpaque);
[[nodiscard]] Image withBorder(Image picture, const Border& border);

}  // namespace snip::draw
