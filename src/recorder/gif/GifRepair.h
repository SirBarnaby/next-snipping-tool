#pragma once

#include <cstdint>
#include <filesystem>
#include <istream>

namespace snip::recorder::gif {

// How many bytes of a GIF lead up to the end of its last whole frame, or 0 if it has none. For
// files that GifEncoder began and something cut off, at any byte.
[[nodiscard]] std::uint64_t wholeFramesLength(std::istream& gif);

// Whether it goes on to its proper end, as far as that can be told without looking at the pictures.
[[nodiscard]] bool isComplete(std::istream& gif);

// Turns a GIF that was cut off into a complete one with all its whole frames. A complete one
// stays as it is. Returns false, and leaves the file alone, if there is no whole frame in it.
// Throws std::system_error if the file can't be read or written.
[[nodiscard]] bool finishGif(const std::filesystem::path& file);

}  // namespace snip::recorder::gif
