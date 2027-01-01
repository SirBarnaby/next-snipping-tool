#pragma once

#include "recorder/Clip.h"

#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace snip::recorder::editor {

// Saves clips as videos, in the background and one after the other, while editing goes on. Unlike a GIF a video has
// nothing to do with the app: it is a file for the person, and that is all.
class VideoDesk {
public:
    // Writes a video as that file, in the place of one that is there. Throws if it can't. On a thread of its own.
    using Save = std::function<void(const Clip& clip, const std::wstring& file)>;
    // How it went. Without a failure the file is there.
    using Tell = std::function<void(const std::wstring& file, const std::exception_ptr& failure)>;

    // `later` has something done on the thread of the window. It comes from any thread and must not throw.
    VideoDesk(Save save, std::function<void(std::function<void()>)> later, Tell tell);
    // Waits for the one that is being written. The others are dropped.
    ~VideoDesk() = default;
    VideoDesk(const VideoDesk&) = delete;
    VideoDesk& operator=(const VideoDesk&) = delete;

    void save(const Clip& clip, const std::wstring& file);

private:
    struct Order {
        Clip clip;
        std::wstring file;
    };
    void work(const std::stop_token& stop);

    Save save_;
    std::function<void(std::function<void()>)> later_;
    Tell tell_;
    std::mutex mutex_;
    std::condition_variable_any changed_;
    std::deque<Order> orders_;
    std::jthread worker_;  // last, so that it ends before the rest goes. Not before there is something to do
};

}  // namespace snip::recorder::editor
