#include "recorder/ClipWriter.h"

#include "recorder/FrameRenderer.h"
#include "recorder/gif/Picture.h"

#include <cstddef>
#include <utility>

namespace snip::recorder {
namespace {

// More would take long to choose from, and no table is any better for it.
constexpr std::size_t MostCounted = std::size_t{1} << 18;

// The colors of all that the GIF will write, or nothing if it was told to stop.
std::optional<gif::ColorCounter> countColors(const Clip& clip, const std::stop_token& stop) {
    FrameRenderer renderer(clip);
    gif::Picture before(clip.view.width(), clip.view.height());
    gif::Picture now = before;
    Area missed;  // of `now`, by the frame that only `before` has seen
    gif::ColorCounter colors;
    for (const ClipFrame& frame : clip.frames) {
        if (stop.stop_requested()) {
            return std::nullopt;
        }
        const Image& picture = renderer.render(frame);
        const Area changed = renderer.changed();
        now.copy(picture, around(missed, changed));
        gif::countNewColors(before, now, changed, colors);
        if (colors.entries().size() > MostCounted) {
            colors.joinRare();
        }
        std::swap(before, now);
        missed = changed;
    }
    return colors;
}

}  // namespace

std::optional<WrittenGif> writeGif(const Clip& clip, gif::GifSink& sink, gif::EncodingThreads& threads,
                                   const std::stop_token& stop) {
    std::optional<gif::ColorCounter> colors;
    if (gif::needsAllColors(clip.view.colors)) {
        colors = countColors(clip, stop);
        if (!colors) {
            return std::nullopt;
        }
    }
    WrittenGif written{.frameBytes = std::vector<std::uint64_t>(clip.frames.size()),
                       .palette = std::make_shared<const gif::Palette>(gif::paletteFor(clip.view.colors, colors ? &*colors : nullptr))};
    FrameRenderer renderer(clip);
    gif::GifEncoder encoder(clip.view.width(), clip.view.height(), sink, threads, *written.palette, clip.repeats);
    std::vector<std::size_t> own;  // the frames that the GIF has too
    Hundredths start{0};
    for (const std::size_t i : clip.playOrder()) {
        if (stop.stop_requested()) {
            return std::nullopt;
        }
        const ClipFrame& frame = clip.frames[i];
        const Image& picture = renderer.render(frame);
        if (encoder.add(picture, start, renderer.changed())) {
            own.push_back(i);
        }
        start += frame.delay;
    }
    encoder.finish(start);
    for (std::size_t i = 0; i < own.size(); ++i) {
        written.frameBytes[own[i]] += encoder.frameSizes()[i];
    }
    return written;
}

}  // namespace snip::recorder
