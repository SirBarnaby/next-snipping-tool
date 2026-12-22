#pragma once

#include "core/Image.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

// Reads GIF files for the tests. Written from the GIF89a specification and never from the
// app's encoder, so that a mistake there cannot hide here. Keep it that way: this file and
// the encoder share nothing but snip::Image.
namespace snip::test {

// The file breaks the format, or uses a part of it that the app must never write:
// interlacing, plain text, frames that wait for a key, pixels that aren't square.
class GifError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// What happens to a frame's area when its time is up. The values are the format's own.
enum class GifDisposal : std::uint8_t {
    Unspecified = 0,  // stays, like Keep
    Keep = 1,
    Clear = 2,    // becomes empty
    Restore = 3,  // goes back to what was there before the frame
};

struct GifArea {
    std::uint32_t left = 0;
    std::uint32_t top = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    friend bool operator==(const GifArea&, const GifArea&) = default;
};

struct GifFrame {
    std::uint32_t delay = 0;  // hundredths of a second, as written
    GifDisposal disposal = GifDisposal::Unspecified;
    GifArea area;
    std::optional<std::size_t> ownColors;  // length of its own table; empty when it has none
    std::size_t transparentPixels = 0;      // pixels in the area written as "leave as it is"

    // Waste after the picture data's end code. Readers skip it, and ffmpeg sometimes leaves
    // one byte, so it is no error. The app's own files must have none.
    std::size_t bytesAfterEnd = 0;

    // The whole screen while this frame shows. Alpha is 255 where something has been drawn
    // and 0 where nothing has.
    Image picture;

    // Browsers show a delay of 0 or 1 for a tenth of a second instead.
    [[nodiscard]] bool browsersSlowItDown() const noexcept { return delay < 2; }
};

struct Gif {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::optional<std::size_t> sharedColors;  // length of the shared table; empty when none
    std::optional<std::uint32_t> loopCount;    // 0 is forever; empty when the file doesn't say
    std::vector<GifFrame> frames;              // never empty
};

// Throws GifError, with the reason, for anything malformed.
[[nodiscard]] Gif readGif(std::span<const std::byte> file);

}  // namespace snip::test
