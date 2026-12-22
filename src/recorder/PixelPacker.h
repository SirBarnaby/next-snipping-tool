#pragma once

#include <cstddef>
#include <span>
#include <vector>

// Packs screen pixels fast and without loss, to keep a recording in memory. It uses the codes
// of the QOI image format (qoiformat.org) without its alpha: runs, colors seen shortly before,
// and small steps from the pixel to the left. The screen's alpha means nothing and is dropped.
namespace snip::recorder {

// Replaces what is in `out` with the packed BGRA pixels.
void packPixels(std::span<const std::byte> pixels, std::vector<std::byte>& out);

// Fills whole BGRA pixels, with an opaque alpha, from as many that were packed.
void unpackPixels(const std::byte* packed, std::span<std::byte> pixels);

}  // namespace snip::recorder
