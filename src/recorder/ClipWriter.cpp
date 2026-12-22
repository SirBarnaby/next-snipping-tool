#include "recorder/ClipWriter.h"

#include "recorder/FrameRenderer.h"

#include <cstddef>

namespace snip::recorder {

bool writeGif(const PictureStore& store, const Clip& clip, gif::GifSink& sink,
              gif::EncodingThreads& threads, const std::stop_token& stop) {
    FrameRenderer renderer(store, clip.view);
    gif::GifEncoder encoder(clip.view.width(), clip.view.height(), sink, threads);
    for (const std::size_t i : clip.playOrder()) {
        if (stop.stop_requested()) {
            return false;
        }
        const ClipFrame& frame = clip.frames[i];
        encoder.add(renderer.render(frame), frame.delay);
    }
    encoder.finish();
    return true;
}

}  // namespace snip::recorder
