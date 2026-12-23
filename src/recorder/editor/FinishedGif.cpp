#include "recorder/editor/FinishedGif.h"

#include "recorder/ClipWriter.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>

namespace snip::recorder::editor {
namespace {

// Hands everything on and counts it.
class Counted final : public gif::GifSink {
public:
    explicit Counted(gif::GifSink& sink) : sink_(sink) {}
    void append(std::span<const std::byte> bytes) override {
        sink_.append(bytes);
        bytes_ += bytes.size();
    }
    void replaceStart(std::span<const std::byte> bytes) override { sink_.replaceStart(bytes); }
    [[nodiscard]] std::uint64_t bytes() const noexcept { return bytes_; }

private:
    gif::GifSink& sink_;
    std::uint64_t bytes_ = 0;
};

}  // namespace

FinishedGif::FinishedGif(Clip recorded, std::uint64_t recordedBytes, NewFile newFile, gif::EncodingThreads& threads,
                         std::function<void()> changed, std::chrono::milliseconds wait)
    : recorded_(std::move(recorded)),
      recordedBytes_(recordedBytes),
      newFile_(std::move(newFile)),
      threads_(threads),
      changed_(std::move(changed)),
      wait_(wait),
      latest_(recorded_),
      lastBytes_(recordedBytes) {
    worker_ = std::jthread([this](const std::stop_token& stop) { work(stop); });
}

FinishedGif::~FinishedGif() {
    worker_.request_stop();
    const std::scoped_lock lock(mutex_);
    stopWriting_.request_stop();
}

void FinishedGif::follow(const Clip& clip) {
    {
        const std::scoped_lock lock(mutex_);
        if (clip == latest_) {
            return;
        }
        latest_ = clip;
        ++changes_;
        // Nobody wants the GIF that is being written any more, unless it is to be saved.
        if (writing_ && *writing_ != clip && !isRequested(*writing_)) {
            stopWriting_.request_stop();
        }
    }
    wake_.notify_all();
    changed_();
}

FinishedGif::Size FinishedGif::size() {
    const std::scoped_lock lock(mutex_);
    if (latest_ == recorded_) {
        return {.bytes = recordedBytes_};
    }
    const bool isKnown = isFinished(latest_) && !finished_->failure;
    return {.bytes = isKnown ? finished_->bytes : lastBytes_, .isOld = !isKnown};
}

void FinishedGif::whenFinished(std::function<void(const Result&)> tell) {
    std::optional<Result> result;
    {
        const std::scoped_lock lock(mutex_);
        // One that failed is tried again, because the disk may have room by now.
        if (isFinished(latest_) && (latest_ == recorded_ || !finished_->failure)) {
            result = resultFor(latest_);
        } else {
            requests_.push_back({.clip = latest_, .tell = std::move(tell)});
            if (writing_ && *writing_ != latest_ && !isRequested(*writing_)) {
                stopWriting_.request_stop();
            }
        }
    }
    if (result) {
        tell(*result);
    } else {
        wake_.notify_all();
    }
}

bool FinishedGif::isFinished(const Clip& clip) const {
    return clip == recorded_ || (finished_ && finished_->clip == clip);
}

FinishedGif::Result FinishedGif::resultFor(const Clip& clip) const {
    return clip == recorded_ ? Result{.clip = clip, .file = nullptr, .bytes = recordedBytes_, .failure = nullptr}
                             : *finished_;
}

bool FinishedGif::isRequested(const Clip& clip) const {
    return std::ranges::any_of(requests_, [&](const Request& request) { return request.clip == clip; });
}

void FinishedGif::work(const std::stop_token& stop) {
    std::unique_lock lock(mutex_);
    while (const std::optional<Clip> clip = nextClip(lock, stop)) {
        writing_ = clip;
        stopWriting_ = std::stop_source{};
        const std::stop_token stopWriting = stopWriting_.get_token();
        lock.unlock();
        std::optional<Result> result = write(*clip, stopWriting);
        lock.lock();
        writing_.reset();
        if (!result || stop.stop_requested()) {
            continue;  // there is a newer clip
        }
        if (!result->failure) {
            lastBytes_ = result->bytes;
        }
        finished_ = std::move(result);
        const Result told = *finished_;
        std::vector<Request> answered;
        std::erase_if(requests_, [&](Request& request) {
            const bool isAnswered = request.clip == told.clip;
            if (isAnswered) {
                answered.push_back(std::move(request));
            }
            return isAnswered;
        });
        lock.unlock();
        for (const Request& request : answered) {
            request.tell(told);
        }
        changed_();
        lock.lock();
    }
}

// What is to be saved comes first, and at once. Otherwise the clip as it is now, after a moment
// without a change. Nothing at the end.
std::optional<Clip> FinishedGif::nextClip(std::unique_lock<std::mutex>& lock, const std::stop_token& stop) {
    while (wake_.wait(lock, stop, [this] { return !requests_.empty() || !isFinished(latest_); }) &&
           !stop.stop_requested()) {
        if (!requests_.empty()) {
            return requests_.front().clip;
        }
        const std::uint64_t seen = changes_;
        const bool isDisturbed =
            wake_.wait_for(lock, stop, wait_, [&] { return changes_ != seen || !requests_.empty(); });
        if (!isDisturbed && !stop.stop_requested()) {
            return latest_;
        }
    }
    return std::nullopt;
}

std::optional<FinishedGif::Result> FinishedGif::write(const Clip& clip, const std::stop_token& stop) {
    Result result{.clip = clip, .file = nullptr, .bytes = 0, .failure = nullptr};
    try {
        std::shared_ptr<gif::GifSink> file = newFile_();
        Counted counted(*file);
        if (!writeGif(clip, counted, threads_, stop)) {
            return std::nullopt;
        }
        result.file = std::move(file);
        result.bytes = counted.bytes();
    } catch (...) {  // the window says that it couldn't be saved
        result.failure = std::current_exception();
    }
    return result;
}

}  // namespace snip::recorder::editor
