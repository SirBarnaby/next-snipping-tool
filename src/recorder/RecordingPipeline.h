#pragma once

#include "recorder/Clip.h"
#include "recorder/Hundredths.h"
#include "recorder/PictureStore.h"
#include "recorder/Pointer.h"
#include "recorder/Tiles.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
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
    std::optional<Patch> changed;  // since the frame before. Nothing if only the pointer is different
    PointerPlace pointer;
    Hundredths start{0};  // from the start of the GIF
};

// What the pipeline reports, on threads of its own, so the pipeline must not be destroyed in
// there. `failure` is null if all went well.
struct RecordingEvents {
    // Right after stop(). The clip ends where keeping frames failed, and has no frames if
    // nothing was captured. If this throws, it is called once more with that failure instead of
    // the clip.
    std::function<void(Clip clip, std::exception_ptr failure)> kept;
    // The file is complete, or can't be. That can be long before stop(). The clip is whole all
    // the same, and can be written again somewhere else.
    std::function<void(std::exception_ptr failure)> written;
    // Keeping or writing went wrong, so it makes no sense to go on recording. Comes as soon as
    // that happens, and twice if both do. Can be left empty.
    std::function<void(std::exception_ptr failure)> failed;
    // How long each picture took to keep, for measuring. Can be left empty.
    std::function<void(std::chrono::nanoseconds took)> stored;
};

// Takes frames from the capture, keeps them for editing and writes the GIF. Both happen on
// threads of its own, so the capture never waits. Writing may fall behind without losing
// frames, because it reads the ones that were kept.
class RecordingPipeline {
public:
    // Keeps using the sink and threads until it is destroyed. That doesn't wait for frames that
    // are not written yet, and after it nothing is reported. `prepareWriting` runs first on the
    // thread that writes, to set its priority, and `prepareKeeping` on the one that keeps the frames.
    RecordingPipeline(std::shared_ptr<PictureStore> store, bool showsPointer, gif::GifSink& sink,
                      gif::EncodingThreads& threads, RecordingEvents events,
                      const std::function<void()>& prepareWriting = {}, const std::function<void()>& prepareKeeping = {});

    // The first frame needs a whole picture. If too many frames wait to be kept, this one takes the
    // place of the newest of them, with everything that had changed in that one too. So what the
    // screen shows last is always in the GIF.
    void add(CapturedFrame frame);
    // Whether the next frame gets a place of its own.
    [[nodiscard]] bool hasRoom();

    // One to capture into, used before if there is one. That saves getting memory anew.
    [[nodiscard]] Patch sparePatch();

    // No frames come after this. `length` is how long the GIF is.
    void stop(Hundredths length);

    // Whether no frame has been kept.
    [[nodiscard]] bool isEmpty();

    // What each frame of the clip takes in the file. Only once `written` has come without a failure.
    [[nodiscard]] std::vector<std::uint64_t> frameBytes();

    // Something went wrong, so it makes no sense to go on recording.
    [[nodiscard]] bool hasFailed() const noexcept { return failed_; }

private:
    void fail(const std::exception_ptr& failure);
    void keepFrames(const std::stop_token& stop);
    [[nodiscard]] std::optional<CapturedFrame> nextCaptured(const std::stop_token& stop);
    void keep(CapturedFrame captured);
    void writeFrames(const std::stop_token& stop);
    void writeFile(const std::stop_token& stop);
    struct FrameToWrite {
        ClipFrame frame;
        Hundredths start;
    };
    [[nodiscard]] std::optional<FrameToWrite> frameToWrite(std::size_t place,
                                                           gif::GifEncoder& encoder,
                                                           const std::stop_token& stop);

    gif::GifSink& sink_;
    gif::EncodingThreads& threads_;
    RecordingEvents events_;

    std::atomic<bool> failed_ = false;

    std::mutex mutex_;  // for everything below
    std::condition_variable_any changed_;
    std::deque<CapturedFrame> captured_;
    std::vector<Patch> spare_;
    std::optional<Hundredths> length_;  // since the recording was stopped
    bool allKept_ = false;
    Clip clip_;
    std::vector<Hundredths> starts_;  // of the frames in the clip
    std::vector<std::uint64_t> frameBytes_;

    std::jthread keeper_;
    std::jthread writer_;
};

}  // namespace snip::recorder
