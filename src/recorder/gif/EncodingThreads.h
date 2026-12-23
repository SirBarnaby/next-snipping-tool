#pragma once

#include "recorder/gif/FrameEncoder.h"
#include "recorder/gif/GifFormat.h"

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <stop_token>
#include <thread>
#include <vector>

namespace snip::recorder::gif {

// Works on several frames at once. Frames start in the order they are given.
class EncodingThreads {
public:
    // How many threads to make on a PC with that many cores: one core stays free for the rest.
    [[nodiscard]] static std::size_t countFor(std::size_t cores) noexcept;

    // `prepareThread` runs first on each thread, to set its name and priority.
    explicit EncodingThreads(std::size_t count, const std::function<void()>& prepareThread = {});

    [[nodiscard]] std::future<Bytes> start(FrameTask frame);
    [[nodiscard]] std::size_t count() const noexcept { return threads_.size(); }

    // While pictures still come, about half of the threads rest, or they would keep the thread
    // that stores the pictures from its memory, and pictures would be left out. All of them work
    // at first. What they write doesn't depend on how many there are.
    void leaveRoom(bool leaves);

private:
    using Task = std::packaged_task<Bytes(FrameEncoder&)>;

    void run(FrameEncoder& encoder, const std::stop_token& stop);

    std::mutex mutex_;
    std::condition_variable_any changed_;
    std::queue<Task> tasks_;
    std::size_t working_ = 0;
    std::size_t mostWorking_;
    std::vector<std::jthread> threads_;  // last, so that they end before the rest goes
};

}  // namespace snip::recorder::gif
