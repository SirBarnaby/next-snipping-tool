#include "recorder/RecordingPipeline.h"

#include "recorder/FrameRenderer.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <utility>

namespace snip::recorder {
namespace {

// Enough for a hiccup of the PC, and at most 64 MB for a whole 1920x1080 screen.
constexpr std::size_t MostWaiting = 8;

// One to capture into while the one before is being kept.
constexpr std::size_t MostSpare = 2;

// After a crash, this much at the end of the recording may be missing.
constexpr std::chrono::seconds LongestOffDisk{1};

}  // namespace

RecordingPipeline::RecordingPipeline(std::shared_ptr<PictureStore> store, bool showsPointer,
                                     gif::GifSink& sink, gif::EncodingThreads& threads,
                                     RecordingEvents events,
                                     const std::function<void()>& prepareWriting, const std::function<void()>& prepareKeeping)
    : sink_(sink), threads_(threads), events_(std::move(events)) {
    clip_.view = {.crop = {.right = store->width(), .bottom = store->height()},
                  .showsPointer = showsPointer};
    clip_.store = std::move(store);
    threads_.leaveRoom(true);
    keeper_ = std::jthread([this, prepareKeeping](const std::stop_token& stop) {
        if (prepareKeeping) {
            prepareKeeping();
        }
        keepFrames(stop);
    });
    writer_ = std::jthread([this, prepareWriting](const std::stop_token& stop) {
        if (prepareWriting) {
            prepareWriting();
        }
        writeFrames(stop);
    });
}

void RecordingPipeline::add(CapturedFrame frame) {
    {
        const std::lock_guard lock(mutex_);
        if (captured_.size() < MostWaiting) {
            captured_.push_back(std::move(frame));
        } else {
            CapturedFrame& newest = captured_.back();
            if (!frame.changed) {
                frame.changed = std::move(newest.changed);
            } else if (newest.changed) {
                frame.changed->addOlder(*newest.changed);
                spare_.push_back(std::move(*newest.changed));
            }
            newest = std::move(frame);
        }
    }
    changed_.notify_all();
}

bool RecordingPipeline::hasRoom() {
    const std::lock_guard lock(mutex_);
    return captured_.size() < MostWaiting;
}

Patch RecordingPipeline::sparePatch() {
    const std::lock_guard lock(mutex_);
    if (spare_.empty()) {
        return {};
    }
    Patch patch = std::move(spare_.back());
    spare_.pop_back();
    return patch;
}

bool RecordingPipeline::isEmpty() {
    const std::lock_guard lock(mutex_);
    return starts_.empty();
}

void RecordingPipeline::stop(Hundredths length) {
    {
        const std::lock_guard lock(mutex_);
        length_ = length;
    }
    changed_.notify_all();
    threads_.leaveRoom(false);
}

void RecordingPipeline::fail(const std::exception_ptr& failure) {
    failed_ = true;
    if (events_.failed) {
        events_.failed(failure);
    }
}

void RecordingPipeline::keepFrames(const std::stop_token& stop) {
    std::exception_ptr failure;
    try {
        while (std::optional<CapturedFrame> captured = nextCaptured(stop)) {
            keep(std::move(*captured));
        }
    } catch (...) {
        failure = std::current_exception();
        fail(failure);
    }

    std::unique_lock lock(mutex_);
    // After a failure too, the GIF lasts until the recording is stopped.
    if (!changed_.wait(lock, stop, [this] { return length_.has_value(); })) {
        return;
    }
    if (!clip_.frames.empty()) {
        clip_.frames.back().delay = std::max(*length_ - starts_.back(), ShortestDelay);
    }
    allKept_ = true;
    lock.unlock();
    changed_.notify_all();
    try {
        events_.kept(clip_, failure);
    } catch (...) {  // no memory for a copy of so many frames
        events_.kept({}, std::current_exception());
    }
}

std::optional<CapturedFrame> RecordingPipeline::nextCaptured(const std::stop_token& stop) {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, stop, [this] { return !captured_.empty() || length_.has_value(); });
    if (captured_.empty() || stop.stop_requested()) {
        return std::nullopt;
    }
    CapturedFrame captured = std::move(captured_.front());
    captured_.pop_front();
    return captured;
}

void RecordingPipeline::keep(CapturedFrame captured) {
    std::vector<ClipFrame>& frames = clip_.frames;  // only this thread changes it
    ClipFrame frame{.picture = {}, .pointer = std::move(captured.pointer)};
    if (captured.changed) {
        const auto start = std::chrono::steady_clock::now();
        frame.picture = std::make_shared<const StoredPicture>(clip_.store->add(*captured.changed));
        if (events_.stored) {
            events_.stored(std::chrono::steady_clock::now() - start);
        }
    } else if (frames.empty()) {
        throw std::logic_error("The first frame needs a picture");
    }
    {
        const std::lock_guard lock(mutex_);
        if (captured.changed && spare_.size() < MostSpare) {
            spare_.push_back(std::move(*captured.changed));
        }
        if (!frames.empty()) {
            ClipFrame& last = frames.back();
            if (!frame.picture || *frame.picture == *last.picture) {
                frame.picture = last.picture;
            }
            if (frame.picture == last.picture && frame.pointer == last.pointer) {
                return;  // the last one shows for longer
            }
            last.delay = captured.start - starts_.back();
        }
        // The GIF starts with the first frame that is kept, also when an earlier one was left out.
        starts_.push_back(frames.empty() ? Hundredths{0} : captured.start);
        frames.push_back(std::move(frame));
    }
    changed_.notify_all();
}

void RecordingPipeline::writeFrames(const std::stop_token& stop) {
    std::exception_ptr failure;
    try {
        writeFile(stop);
    } catch (...) {
        failure = std::current_exception();
        fail(failure);
    }
    if (!stop.stop_requested()) {
        events_.written(failure);
    }
}

void RecordingPipeline::writeFile(const std::stop_token& stop) {
    FrameRenderer renderer(clip_);
    gif::GifEncoder encoder(clip_.view.width(), clip_.view.height(), sink_, threads_,
                            gif::paletteFor(clip_.view.colors), clip_.repeats);
    std::vector<bool> isOwn;  // or it only made the one before it longer
    while (const auto next = frameToWrite(isOwn.size(), encoder, stop)) {
        const Image& picture = renderer.render(next->frame);
        isOwn.push_back(encoder.add(picture, next->start, renderer.changed()));
    }
    if (!isOwn.empty() && !stop.stop_requested()) {
        encoder.finish(clip_.length());
        std::vector<std::uint64_t> bytes(isOwn.size());
        auto size = encoder.frameSizes().begin();
        std::ranges::transform(isOwn, bytes.begin(), [&](bool own) { return own ? *size++ : 0; });
        const std::lock_guard lock(mutex_);
        frameBytes_ = std::move(bytes);
    }
}

std::vector<std::uint64_t> RecordingPipeline::frameBytes() {
    const std::lock_guard lock(mutex_);
    return frameBytes_;
}

// While the screen stands still, the file gets the frames that the encoder still holds.
std::optional<RecordingPipeline::FrameToWrite> RecordingPipeline::frameToWrite(
    std::size_t place, gif::GifEncoder& encoder, const std::stop_token& stop) {
    const auto isKnown = [&] { return place < starts_.size() || allKept_; };
    std::unique_lock lock(mutex_);
    if (!changed_.wait_for(lock, stop, LongestOffDisk, isKnown) && !stop.stop_requested()) {
        lock.unlock();
        encoder.writeStarted();
        lock.lock();
        changed_.wait(lock, stop, isKnown);
    }
    if (stop.stop_requested() || place >= starts_.size()) {
        return std::nullopt;
    }
    return FrameToWrite{.frame = clip_.frames[place], .start = starts_[place]};
}

}  // namespace snip::recorder
