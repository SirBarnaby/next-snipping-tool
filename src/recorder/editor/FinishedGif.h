#pragma once

#include "recorder/Clip.h"
#include "recorder/ClipWriter.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <vector>

namespace snip::recorder::editor {

// A new GIF in the app's own folder. It is deleted with its last owner, unless it was given away.
class NewGif : public gif::GifSink {
public:
    // Nothing is written any more. Returns where it is.
    [[nodiscard]] virtual std::wstring close() = 0;
    virtual void giveAway() noexcept = 0;
    // Whoever it was given to couldn't take it, and it is still where it was.
    virtual void takeBack() noexcept = 0;
};

// The GIF of a clip that is being edited. It is really written, in the background and a moment
// after the last change, so its size is known and saving it takes no time. Until something is
// changed the recorded GIF is right, and nothing is written.
class FinishedGif {
public:
    using NewFile = std::function<std::shared_ptr<NewGif>()>;

    struct Size {
        std::uint64_t bytes = 0;
        bool isOld = false;  // the clip has changed since
    };
    struct Result {
        Clip clip;
        std::shared_ptr<NewGif> file;  // null if the recorded GIF is right, or it failed
        std::uint64_t bytes = 0;
        std::exception_ptr failure;
        WrittenGif written = {};
    };

    // A GIF that was written.
    struct Known {
        Clip clip;
        WrittenGif written;
    };

    // After the last change. Longer if writing the GIF takes long, or it would begin again and
    // again while somebody edits. Saving never waits.
    static constexpr std::chrono::milliseconds ShortestWait{333};
    static constexpr std::chrono::milliseconds LongestWait{3000};

    // `changed` is called on a thread of its own whenever size() may say something else. It must
    // not throw, or destroy this. `prepare` is called there first. Keeps using the threads until it
    // is destroyed. `file` is the GIF that the clip was read from, if it was. As long as nothing is
    // changed it is copied and not made again. `frameBytes` are those of the recorded GIF, if they are known.
    FinishedGif(Clip recorded, std::uint64_t recordedBytes, NewFile newFile, gif::EncodingThreads& threads,
                std::function<void()> changed, std::chrono::milliseconds wait = ShortestWait,
                std::function<void()> prepare = {}, std::filesystem::path file = {}, std::vector<std::uint64_t> frameBytes = {});
    ~FinishedGif();
    FinishedGif(const FinishedGif&) = delete;
    FinishedGif& operator=(const FinishedGif&) = delete;

    // The clip is this one now.
    void follow(const Clip& clip);
    [[nodiscard]] Size size();
    // The one that was written last, or the recorded one. Its clip can be older than the one now.
    [[nodiscard]] std::shared_ptr<const Known> known();

    // Calls back with the GIF of that clip, at once or when it is written. The file belongs to
    // whoever asked, so asking again writes another one. Changes don't matter to it. On whatever
    // thread that happens, and never after this is gone.
    void whenFinished(const Clip& clip, std::function<void(const Result&)> tell);
    // The recorded GIF is no longer to be had, because an edited one took its place.
    void recordedIsReplaced();

private:
    struct Request {
        Clip clip;
        std::function<void(const Result&)> tell;
    };

    [[nodiscard]] bool isKnown(const Clip& clip) const;  // its size
    [[nodiscard]] std::optional<Result> takeFinished(const Clip& clip);
    void stopUnlessWanted(const Clip& clip);
    void work(const std::stop_token& stop);
    [[nodiscard]] std::optional<Clip> nextClip(std::unique_lock<std::mutex>& lock, const std::stop_token& stop);
    [[nodiscard]] std::optional<Result> write(const Clip& clip, const std::stop_token& stop);

    const Clip recorded_;
    const std::uint64_t recordedBytes_;
    NewFile newFile_;
    gif::EncodingThreads& threads_;
    std::function<void()> changed_;
    const std::chrono::milliseconds shortestWait_;
    const std::filesystem::path file_;
    AllColors colors_;  // only for the thread

    std::mutex mutex_;  // for everything below
    std::condition_variable_any wake_;
    Clip latest_;
    std::uint64_t changes_ = 0;
    std::optional<Result> finished_;  // the latest. Its file is null once somebody has it
    bool isReplaced_ = false;
    std::uint64_t lastBytes_;
    std::shared_ptr<const Known> recordedGif_;
    std::shared_ptr<const Known> known_;
    std::chrono::milliseconds wait_;
    std::vector<Request> requests_;
    std::optional<Clip> writing_;
    std::stop_source stopWriting_;

    std::jthread worker_;  // last, so that it ends before the rest goes
};

}  // namespace snip::recorder::editor
