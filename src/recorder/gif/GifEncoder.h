#pragma once

#include "core/Image.h"
#include "recorder/Hundredths.h"
#include "recorder/gif/Area.h"
#include "recorder/gif/ColorCounter.h"
#include "recorder/gif/ColorTable.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifFormat.h"
#include "recorder/gif/Picture.h"
#include "recorder/gif/RowProgress.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <future>
#include <memory>
#include <optional>
#include <span>

namespace snip::recorder::gif {

// Where the file goes. An exception thrown here comes out of the encoder's add() or finish(),
// and that encoder can't be used any more.
class GifSink {
public:
    GifSink() = default;
    GifSink(const GifSink&) = delete;
    GifSink& operator=(const GifSink&) = delete;
    GifSink(GifSink&&) = delete;
    GifSink& operator=(GifSink&&) = delete;
    virtual ~GifSink() = default;

    virtual void append(std::span<const std::byte> bytes) = 0;
    // Replaces what the file starts with. Never longer than what was appended first.
    virtual void replaceStart(std::span<const std::byte> bytes) = 0;
};

// Writes a GIF while it is being recorded, frame by frame. A file that is cut off after any
// call still opens, with the frames that were written by then.
class GifEncoder {
public:
    // Keeps using `sink` and `threads` until it is destroyed.
    GifEncoder(std::uint32_t width, std::uint32_t height, GifSink& sink, EncodingThreads& threads);

    // Frames in order, each with the time it shows. Throws std::invalid_argument for a frame of
    // another size or a delay below ShortestDelay.
    void add(const Image& image, Hundredths delay);

    // Completes the file. Throws std::logic_error if there was no frame.
    void finish();

    [[nodiscard]] std::uint64_t bytesWritten() const noexcept { return bytesWritten_; }

private:
    // A frame on its way to the file. The last one stays until its delay is final.
    struct Pending {
        Hundredths delay{};
        std::future<Bytes> frame;
    };

    [[nodiscard]] bool shareNewColors(const Picture& picture, const Area& area);
    [[nodiscard]] bool findMissingColors(const Picture& picture, const Area& area);
    void startFile(const Picture& first);
    void writeReady();
    void writeFirst();
    void write(const Bytes& bytes);

    std::uint32_t width_;
    std::uint32_t height_;
    GifSink& sink_;
    EncodingThreads& threads_;
    std::uint64_t bytesWritten_ = 0;
    bool finished_ = false;

    std::shared_ptr<const Picture> latest_;
    std::shared_ptr<Picture> shown_;
    std::shared_ptr<const RowProgress> latestProgress_;
    std::optional<ColorTable> sharedTable_;
    ColorCounter missingColors_;
    std::deque<Pending> pending_;
};

}  // namespace snip::recorder::gif
