#pragma once

#include "core/Image.h"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace snip::files {

// A picture as a PNG file has it. COM must be initialized on the thread.
[[nodiscard]] std::vector<std::byte> toPng(const Image& image);
// Nothing if it is no picture that Windows can read. Any kind of them will do, and a photo is upright.
[[nodiscard]] std::optional<Image> fromPng(std::span<const std::byte> bytes);

}  // namespace snip::files
