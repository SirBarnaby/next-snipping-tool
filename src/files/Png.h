#pragma once

#include "core/Image.h"

#include <cstddef>
#include <vector>

namespace snip::files {

// A picture as a PNG file has it. COM must be initialized on the thread.
[[nodiscard]] std::vector<std::byte> toPng(const Image& image);

}  // namespace snip::files
