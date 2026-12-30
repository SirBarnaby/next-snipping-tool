#pragma once

#include "core/Image.h"
#include "recorder/Area.h"

#include <cstdint>

namespace snip::recorder::editor {

// A part of a picture, this many times as large. Every pixel becomes a square.
[[nodiscard]] Image magnified(const Image& picture, const Area& part, std::uint32_t times);

}  // namespace snip::recorder::editor
