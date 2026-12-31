#pragma once

#include "core/Image.h"
#include "recorder/Area.h"
#include "recorder/Hundredths.h"
#include "recorder/gif/ColorCounter.h"
#include "recorder/gif/ColorTable.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifFormat.h"
#include "recorder/gif/Palette.h"
#include "recorder/gif/Picture.h"
#include "recorder/gif/RowProgress.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <vector>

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
    GifEncoder(std::uint32_t width, std::uint32_t height, GifSink& sink, EncodingThreads& threads,
               Palette palette = {}, std::uint32_t repeats = RepeatsForever);

    // Frames in order, each with the time it starts to show. Throws std::invalid_argument for a
    // frame of another size or one that starts less than ShortestDelay after the one before.
    // Outside of `changed` it has to be the same as the one before, and nobody looks there. If it is the
    // same everywhere, the one before shows for longer instead.
    void add(const Image& image, Hundredths start, const Area& changed);
    void add(const Image& image, Hundredths start) { add(image, start, whole()); }

    // Writes every frame but the newest, which stays until it is known how long it shows.
    void writeStarted();

    // Completes the file. Throws std::logic_error if there was no frame.
    void finish(Hundredths end);

    // How many bytes each of them has taken. 0 for one that only made the one before it longer, or that isn't
    // written yet.
    [[nodiscard]] const std::vector<std::uint64_t>& frameSizes() const noexcept { return frameSizes_; }

private:
    // A picture that was the latest once. When it is used again, only what it has missed since then
    // has to be copied.
    struct Older {
        std::shared_ptr<Picture> picture;
        Area missed;
    };
    // A frame on its way to the file.
    struct Pending {
        std::size_t number = 0;  // among all that were added
        Hundredths start{};
        Older before;  // free again when this frame is ready
        std::future<Bytes> frame;
    };

    [[nodiscard]] bool shareNewColors(const Picture& picture, const Area& area);
    [[nodiscard]] bool findMissingColors(const Picture& picture, const Area& area);
    [[nodiscard]] Area whole() const noexcept { return {.right = width_, .bottom = height_}; }
    [[nodiscard]] Older spareOne();
    void startFile(const Picture& first, const Area& area);
    void checkTime(Hundredths time) const;
    void writeReady();
    void writeFirst(Hundredths end);

    std::uint32_t width_;
    std::uint32_t height_;
    GifSink& sink_;
    EncodingThreads& threads_;
    const Palette palette_;
    const Start start_;
    bool finished_ = false;

    std::shared_ptr<Picture> latest_;
    std::vector<Older> spare_;  // getting that much memory anew takes time
    std::shared_ptr<Picture> shown_;
    std::shared_ptr<const RowProgress> latestProgress_;
    std::optional<ColorTable> sharedTable_;
    ColorCounter missingColors_;
    std::deque<Pending> pending_;
    std::vector<std::uint64_t> frameSizes_;
};

}  // namespace snip::recorder::gif
