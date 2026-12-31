#pragma once

#include "core/Image.h"
#include "recorder/Area.h"

#include <cstdint>

namespace snip::editing {

// A part of a picture, this many times as large. Every pixel becomes a square.
[[nodiscard]] Image magnified(const Image& picture, const recorder::Area& part, std::uint32_t times);

}  // namespace snip::editing
