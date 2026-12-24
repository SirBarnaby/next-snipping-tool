#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

// Packs screen pixels fast and without loss, to keep a recording in memory. It uses the codes
// of the QOI image format (qoiformat.org) without its alpha: runs, colors seen shortly before,
// and small steps from the pixel to the left. The screen's alpha means nothing and is dropped.
namespace snip::recorder {

// Replaces what is in `out` with the packed BGRA pixels.
void packPixels(std::span<const std::byte> pixels, std::vector<std::byte>& out);

// Fills whole BGRA pixels, with an opaque alpha, from as many that were packed. Whatever is
// there, it writes only into `pixels`, and reads at most MostBytesPerPixel for each of them.
void unpackPixels(const std::byte* packed, std::span<std::byte> pixels);
inline constexpr std::size_t MostBytesPerPixel = 4;

// How many bytes so many pixels take there. Nothing if they go on after the end.
[[nodiscard]] std::optional<std::size_t> packedSize(std::span<const std::byte> packed, std::size_t pixels) noexcept;

}  // namespace snip::recorder
