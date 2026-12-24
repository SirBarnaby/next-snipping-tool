#include "recorder/ClipWriter.h"

#include "recorder/FrameRenderer.h"

#include <cstddef>

namespace snip::recorder {

bool writeGif(const Clip& clip, gif::GifSink& sink, gif::EncodingThreads& threads,
              const std::stop_token& stop) {
    FrameRenderer renderer(clip);
    gif::GifEncoder encoder(clip.view.width(), clip.view.height(), sink, threads);
    Hundredths start{0};
    for (const std::size_t i : clip.playOrder()) {
        if (stop.stop_requested()) {
            return false;
        }
        const ClipFrame& frame = clip.frames[i];
        const Image& picture = renderer.render(frame);
        encoder.add(picture, start, renderer.changed());
        start += frame.delay;
    }
    encoder.finish(start);
    return true;
}

}  // namespace snip::recorder
