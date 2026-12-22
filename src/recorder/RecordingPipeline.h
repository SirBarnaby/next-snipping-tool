#pragma once

#include "core/Image.h"
#include "recorder/Clip.h"
#include "recorder/Hundredths.h"
#include "recorder/PictureStore.h"
#include "recorder/Pointer.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <vector>

namespace snip::recorder {

struct CapturedFrame {
    std::optional<Image> picture;  // nothing if only the pointer is different
    PointerPlace pointer;
    Hundredths start{0};  // from the start of the GIF
};

struct RecordingResult {
    Clip clip;  // without frames if nothing was captured
    // What went wrong, or null. If keeping frames failed, the clip and the file end there. If
    // writing failed, the clip is whole and can be written again somewhere else.
    std::exception_ptr keepingFailed;
    std::exception_ptr writingFailed;
};

// Takes frames from the capture, keeps them for editing and writes the GIF. Both happen on
// threads of its own, so the capture never waits. Writing may fall behind without losing
// frames, because it reads the ones that were kept.
class RecordingPipeline {
public:
    // Keeps using the store, sink and threads until it is destroyed. `finished` is called once,
    // on one of its threads, when the file is complete or can't be completed.
    RecordingPipeline(PictureStore& store, const View& view, gif::GifSink& sink,
                      gif::EncodingThreads& threads, std::function<void()> finished);
    // Doesn't wait for frames that are not written yet, and doesn't call `finished` any more.
    ~RecordingPipeline();
    RecordingPipeline(const RecordingPipeline&) = delete;
    RecordingPipeline& operator=(const RecordingPipeline&) = delete;
    RecordingPipeline(RecordingPipeline&&) = delete;
    RecordingPipeline& operator=(RecordingPipeline&&) = delete;

    // Returns false if too many frames wait to be kept. The frame is then left out, and the
    // one before it shows for longer. The first frame needs a picture.
    [[nodiscard]] bool add(CapturedFrame frame);

    // An image to capture into, used before if there is one. That saves getting memory anew.
    [[nodiscard]] Image spareImage();

    // No frames come after this. `length` is how long the GIF is.
    void stop(Hundredths length);

    // Something went wrong, so it makes no sense to go on recording.
    [[nodiscard]] bool hasFailed() const noexcept { return failed_; }
    [[nodiscard]] std::uint64_t bytesWritten() const noexcept { return bytesWritten_; }

    // Only after `finished` was called, and only once.
    [[nodiscard]] RecordingResult takeResult();

private:
    void keepFrames(const std::stop_token& stop);
    [[nodiscard]] std::optional<CapturedFrame> nextCaptured(const std::stop_token& stop);
    void keep(CapturedFrame captured);
    void writeFrames(const std::stop_token& stop);
    void writeFile(const std::stop_token& stop);
    [[nodiscard]] std::optional<ClipFrame> frameToWrite(std::size_t place,
                                                        const std::stop_token& stop);

    PictureStore& store_;
    gif::GifSink& sink_;
    gif::EncodingThreads& threads_;
    std::function<void()> finished_;

    std::atomic<bool> failed_ = false;
    std::atomic<std::uint64_t> bytesWritten_ = 0;

    std::mutex mutex_;  // for everything below
    std::condition_variable_any changed_;
    std::deque<CapturedFrame> captured_;
    std::vector<Image> spare_;
    std::optional<Hundredths> length_;  // since the recording was stopped
    bool allKept_ = false;
    Hundredths latestStart_{0};
    RecordingResult result_;

    std::jthread keeper_;
    std::jthread writer_;
};

}  // namespace snip::recorder
