#pragma once

#include "recorder/Clip.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <vector>

namespace snip::recorder::editor {

// The GIF of a clip that is being edited. It is really written, in the background and a moment
// after the last change, so its size is known and saving it takes no time. Until something is
// changed the recorded GIF is right, and nothing is written.
class FinishedGif {
public:
    // Makes a place for a new GIF. It is thrown away with its last owner.
    using NewFile = std::function<std::shared_ptr<gif::GifSink>()>;

    struct Size {
        std::uint64_t bytes = 0;
        bool isOld = false;  // the clip has changed since
    };
    struct Result {
        Clip clip;
        std::shared_ptr<gif::GifSink> file;  // null if the recorded GIF is right, or it failed
        std::uint64_t bytes = 0;
        std::exception_ptr failure;
    };

    static constexpr std::chrono::milliseconds AfterLastChange{333};

    // `changed` is called on a thread of its own whenever size() may say something else. It must
    // not throw, or destroy this. Keeps using the threads until it is destroyed.
    FinishedGif(Clip recorded, std::uint64_t recordedBytes, NewFile newFile, gif::EncodingThreads& threads,
                std::function<void()> changed, std::chrono::milliseconds wait = AfterLastChange);
    ~FinishedGif();
    FinishedGif(const FinishedGif&) = delete;
    FinishedGif& operator=(const FinishedGif&) = delete;

    // The clip is this one now.
    void follow(const Clip& clip);
    [[nodiscard]] Size size();

    // Calls back with the GIF of the clip as it is now, at once or when it is written. Later
    // changes don't matter to it. On whatever thread that happens, and never after this is gone.
    void whenFinished(std::function<void(const Result&)> tell);

private:
    struct Request {
        Clip clip;
        std::function<void(const Result&)> tell;
    };

    [[nodiscard]] bool isFinished(const Clip& clip) const;
    [[nodiscard]] Result resultFor(const Clip& clip) const;
    [[nodiscard]] bool isRequested(const Clip& clip) const;
    void work(const std::stop_token& stop);
    [[nodiscard]] std::optional<Clip> nextClip(std::unique_lock<std::mutex>& lock, const std::stop_token& stop);
    [[nodiscard]] std::optional<Result> write(const Clip& clip, const std::stop_token& stop);

    const Clip recorded_;
    const std::uint64_t recordedBytes_;
    NewFile newFile_;
    gif::EncodingThreads& threads_;
    std::function<void()> changed_;
    std::chrono::milliseconds wait_;

    std::mutex mutex_;  // for everything below
    std::condition_variable_any wake_;
    Clip latest_;
    std::uint64_t changes_ = 0;
    std::optional<Result> finished_;
    std::uint64_t lastBytes_;
    std::vector<Request> requests_;
    std::optional<Clip> writing_;
    std::stop_source stopWriting_;

    std::jthread worker_;  // last, so that it ends before the rest goes
};

}  // namespace snip::recorder::editor
