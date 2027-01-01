#pragma once

#include "core/FileNames.h"
#include "core/Image.h"

#include <cstddef>
#include <vector>

namespace snip::app {

// A picture as a file of this format has it. COM must be initialized on the thread.
[[nodiscard]] std::vector<std::byte> packAs(const Image& picture, PictureFormat format);

}  // namespace snip::app
