#include "recorder/RecordingPipeline.h"

#include "recorder/FrameRenderer.h"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <utility>

namespace snip::recorder {
namespace {

// Enough for a hiccup of the PC, and at most 64 MB for a whole 1920x1080 screen.
constexpr std::size_t MostWaiting = 8;

}  // namespace

RecordingPipeline::RecordingPipeline(PictureStore& store, const View& view, gif::GifSink& sink,
                                     gif::EncodingThreads& threads, std::function<void()> finished)
    : store_(store), sink_(sink), threads_(threads), finished_(std::move(finished)) {
    result_.clip.view = view;
    keeper_ = std::jthread([this](const std::stop_token& stop) { keepFrames(stop); });
    writer_ = std::jthread([this](const std::stop_token& stop) { writeFrames(stop); });
}

RecordingPipeline::~RecordingPipeline() {
    keeper_.request_stop();
    writer_.request_stop();
}

bool RecordingPipeline::add(CapturedFrame frame) {
    {
        const std::lock_guard lock(mutex_);
        if (captured_.size() >= MostWaiting) {
            return false;
        }
        captured_.push_back(std::move(frame));
    }
    changed_.notify_all();
    return true;
}

Image RecordingPipeline::spareImage() {
    {
        const std::lock_guard lock(mutex_);
        if (!spare_.empty()) {
            Image image = std::move(spare_.back());
            spare_.pop_back();
            return image;
        }
    }
    return {store_.width(), store_.height()};
}

void RecordingPipeline::stop(Hundredths length) {
    {
        const std::lock_guard lock(mutex_);
        length_ = length;
    }
    changed_.notify_all();
}

RecordingResult RecordingPipeline::takeResult() {
    const std::lock_guard lock(mutex_);
    return std::move(result_);
}

void RecordingPipeline::keepFrames(const std::stop_token& stop) {
    try {
        while (std::optional<CapturedFrame> captured = nextCaptured(stop)) {
            keep(std::move(*captured));
        }
    } catch (...) {
        failed_ = true;
        const std::lock_guard lock(mutex_);
        result_.keepingFailed = std::current_exception();
    }

    std::unique_lock lock(mutex_);
    // After a failure too, the GIF lasts until the recording is stopped.
    if (!changed_.wait(lock, stop, [this] { return length_.has_value(); })) {
        return;
    }
    if (!result_.clip.frames.empty()) {
        result_.clip.frames.back().delay = std::max(*length_ - latestStart_, ShortestDelay);
    }
    allKept_ = true;
    lock.unlock();
    changed_.notify_all();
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
    std::shared_ptr<const StoredPicture> picture;
    if (captured.picture) {
        picture = std::make_shared<const StoredPicture>(store_.add(*captured.picture));
    }
    {
        const std::lock_guard lock(mutex_);
        std::vector<ClipFrame>& frames = result_.clip.frames;
        if (!frames.empty()) {
            frames.back().delay = captured.start - latestStart_;
        }
        if (!picture) {
            if (frames.empty()) {
                throw std::logic_error("The first frame needs a picture");
            }
            picture = frames.back().picture;
        }
        frames.push_back({.picture = std::move(picture), .pointer = std::move(captured.pointer)});
        latestStart_ = captured.start;
        if (captured.picture) {
            spare_.push_back(std::move(*captured.picture));
        }
    }
    changed_.notify_all();
}

void RecordingPipeline::writeFrames(const std::stop_token& stop) {
    try {
        writeFile(stop);
    } catch (...) {
        failed_ = true;
        const std::lock_guard lock(mutex_);
        result_.writingFailed = std::current_exception();
    }
    {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, stop, [this] { return allKept_; });
    }
    if (!stop.stop_requested()) {
        finished_();
    }
}

void RecordingPipeline::writeFile(const std::stop_token& stop) {
    const View view = result_.clip.view;
    FrameRenderer renderer(store_, view);
    gif::GifEncoder encoder(view.width(), view.height(), sink_, threads_);
    std::size_t written = 0;
    while (const std::optional<ClipFrame> frame = frameToWrite(written, stop)) {
        encoder.add(renderer.render(*frame), frame->delay);
        bytesWritten_ = encoder.bytesWritten();
        ++written;
    }
    if (written > 0 && !stop.stop_requested()) {
        encoder.finish();
        bytesWritten_ = encoder.bytesWritten();
    }
}

// A frame can be written once it is known how long it shows, which is when the next one starts.
std::optional<ClipFrame> RecordingPipeline::frameToWrite(std::size_t place,
                                                         const std::stop_token& stop) {
    const std::vector<ClipFrame>& frames = result_.clip.frames;
    std::unique_lock lock(mutex_);
    changed_.wait(lock, stop, [&] { return place + 1 < frames.size() || allKept_; });
    if (stop.stop_requested() || place >= frames.size()) {
        return std::nullopt;
    }
    return frames[place];
}

}  // namespace snip::recorder
