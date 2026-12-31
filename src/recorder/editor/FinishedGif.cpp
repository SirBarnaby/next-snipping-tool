#include "recorder/editor/FinishedGif.h"

#include "recorder/ClipWriter.h"

#include <algorithm>
#include <cstddef>
#include <fstream>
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

// False if it can't be read to its end, or somebody wants it to stop.
bool copy(const std::filesystem::path& from, gif::GifSink& to, const std::stop_token& stop) {
    std::ifstream in(from, std::ios::binary);
    std::vector<char> piece(std::size_t{1} << 20);
    while (in && !stop.stop_requested()) {
        in.read(piece.data(), static_cast<std::streamsize>(piece.size()));
        to.append(std::as_bytes(std::span(piece)).first(static_cast<std::size_t>(in.gcount())));
    }
    return in.eof() && !stop.stop_requested();
}

}  // namespace

FinishedGif::FinishedGif(Clip recorded, std::uint64_t recordedBytes, NewFile newFile, gif::EncodingThreads& threads,
                         std::function<void()> changed, std::chrono::milliseconds wait, std::function<void()> prepare,
                         std::filesystem::path file, std::vector<std::uint64_t> frameBytes)
    : recorded_(std::move(recorded)),
      recordedBytes_(recordedBytes),
      newFile_(std::move(newFile)),
      threads_(threads),
      changed_(std::move(changed)),
      shortestWait_(wait),
      file_(std::move(file)),
      latest_(recorded_),
      lastBytes_(recordedBytes),
      recordedGif_(std::make_shared<const Known>(Known{.clip = recorded_, .written = {.frameBytes = std::move(frameBytes), .palette = {}}})),
      known_(recordedGif_),
      wait_(wait) {
    worker_ = std::jthread([this, prepare = std::move(prepare)](const std::stop_token& stop) {
        if (prepare) {
            prepare();
        }
        work(stop);
    });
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
        if (clip == recorded_) {
            known_ = recordedGif_;
        }
        stopUnlessWanted(clip);
    }
    wake_.notify_all();
    changed_();
}

FinishedGif::Size FinishedGif::size() {
    const std::scoped_lock lock(mutex_);
    if (latest_ == recorded_) {
        return {.bytes = recordedBytes_};
    }
    const bool isRight = isKnown(latest_) && !finished_->failure;
    return {.bytes = isRight ? finished_->bytes : lastBytes_, .isOld = !isRight};
}

std::shared_ptr<const FinishedGif::Known> FinishedGif::known() {
    const std::scoped_lock lock(mutex_);
    return known_;
}

void FinishedGif::recordedIsReplaced() {
    const std::scoped_lock lock(mutex_);
    isReplaced_ = true;
}

void FinishedGif::whenFinished(const Clip& clip, std::function<void(const Result&)> tell) {
    std::optional<Result> result;
    {
        const std::scoped_lock lock(mutex_);
        result = takeFinished(clip);
        if (!result) {
            requests_.push_back({.clip = clip, .tell = std::move(tell)});
            stopUnlessWanted(clip);
        }
    }
    if (result) {
        tell(*result);
    } else {
        wake_.notify_all();
    }
}

bool FinishedGif::isKnown(const Clip& clip) const {
    return clip == recorded_ || (finished_ && finished_->clip == clip);
}

// Nothing if it must be written. One that failed is tried again, because the disk may have room
// by now.
std::optional<FinishedGif::Result> FinishedGif::takeFinished(const Clip& clip) {
    if (clip == recorded_ && !isReplaced_) {
        return Result{.clip = clip, .file = nullptr, .bytes = recordedBytes_, .failure = nullptr, .written = recordedGif_->written};
    }
    if (!finished_ || finished_->clip != clip || !finished_->file) {
        return std::nullopt;
    }
    Result result = *finished_;
    finished_->file.reset();
    return result;
}

// The GIF that is being written, when it is another one, and isn't to be saved either.
void FinishedGif::stopUnlessWanted(const Clip& clip) {
    if (writing_ && *writing_ != clip && std::ranges::find(requests_, *writing_, &Request::clip) == requests_.end()) {
        stopWriting_.request_stop();
    }
}

void FinishedGif::work(const std::stop_token& stop) {
    std::unique_lock lock(mutex_);
    while (const std::optional<Clip> clip = nextClip(lock, stop)) {
        writing_ = clip;
        stopWriting_ = std::stop_source{};
        const std::stop_token stopWriting = stopWriting_.get_token();
        lock.unlock();
        const auto start = std::chrono::steady_clock::now();
        std::optional<Result> result = write(*clip, stopWriting);
        const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
        lock.lock();
        wait_ = std::clamp(took / 10, shortestWait_, std::max(shortestWait_, LongestWait));
        writing_.reset();
        if (!result || stop.stop_requested()) {
            continue;  // there is a newer clip
        }
        if (!result->failure) {
            lastBytes_ = result->bytes;
            known_ = std::make_shared<const Known>(Known{.clip = result->clip, .written = result->written});
        }
        finished_ = std::move(result);
        // The first one who asked gets the file.
        const auto asked = std::ranges::find(requests_, finished_->clip, &Request::clip);
        std::function<void(const Result&)> tell;
        const Result told = *finished_;
        if (asked != requests_.end()) {
            tell = std::move(asked->tell);
            requests_.erase(asked);
            finished_->file.reset();
        }
        lock.unlock();
        if (tell) {
            tell(told);
        }
        changed_();
        lock.lock();
    }
}

// What is to be saved comes first, and at once. Otherwise the clip as it is now, after a moment
// without a change. Nothing at the end.
std::optional<Clip> FinishedGif::nextClip(std::unique_lock<std::mutex>& lock, const std::stop_token& stop) {
    while (wake_.wait(lock, stop, [this] { return !requests_.empty() || !isKnown(latest_); }) &&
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
        if (!file_.empty() && clip == recorded_) {
            std::shared_ptr<NewGif> same = newFile_();
            if (Counted counted(*same); copy(file_, counted, stop)) {
                result.file = std::move(same);
                result.bytes = counted.bytes();
                result.written = recordedGif_->written;
                return result;
            }
        }
        std::shared_ptr<NewGif> file = newFile_();
        Counted counted(*file);
        std::optional<WrittenGif> written = writeGif(clip, counted, threads_, stop, &colors_);
        if (!written) {
            return std::nullopt;
        }
        result.written = std::move(*written);
        result.file = std::move(file);
        result.bytes = counted.bytes();
    } catch (...) {  // the window says that it couldn't be saved
        result.failure = std::current_exception();
    }
    return result;
}

}  // namespace snip::recorder::editor
