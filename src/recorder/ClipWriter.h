#pragma once

#include "recorder/Clip.h"
#include "recorder/gif/ColorCounter.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

namespace snip::recorder {

// What there is to know about a GIF once it is written.
struct WrittenGif {
    std::vector<std::uint64_t> frameBytes;  // for each frame of the clip. None if it only made another one longer
    std::shared_ptr<const gif::Palette> palette;
};

// The colors of all frames of the clip that was written last. Looking at all of them takes as long as writing
// them, and most of what somebody changes about a GIF doesn't change its colors.
class AllColors {
public:
    // Null if it was told to stop.
    [[nodiscard]] const gif::ColorCounter* of(const Clip& clip, const std::stop_token& stop);

private:
    std::optional<Clip> clip_;
    gif::ColorCounter colors_;
};

// Writes an edited clip as a GIF. Nothing if it was told to stop, which leaves the file
// unfinished. An exception thrown by the sink comes out of here. `known` are the colors from the last time.
std::optional<WrittenGif> writeGif(const Clip& clip, gif::GifSink& sink, gif::EncodingThreads& threads,
                                   const std::stop_token& stop, AllColors* known = nullptr);

}  // namespace snip::recorder
