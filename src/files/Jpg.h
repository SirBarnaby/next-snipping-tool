#pragma once

#include "core/Image.h"

#include <cstddef>
#include <vector>

namespace snip::files {

// A picture as a JPG file has it. What is see-through is white there. COM must be initialized on the thread.
[[nodiscard]] std::vector<std::byte> toJpg(const Image& image);

}  // namespace snip::files
