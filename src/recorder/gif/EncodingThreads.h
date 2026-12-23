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
    // How many threads to encode with on a PC with that many cores.
    [[nodiscard]] static std::size_t countFor(std::size_t cores) noexcept;

    // `prepareThread` runs first on each thread, to set its name and priority.
    explicit EncodingThreads(std::size_t count, const std::function<void()>& prepareThread = {});

    [[nodiscard]] std::future<Bytes> start(FrameTask frame);
    [[nodiscard]] std::size_t count() const noexcept { return threads_.size(); }

private:
    using Task = std::packaged_task<Bytes(FrameEncoder&)>;

    void run(const std::stop_token& stop);

    std::mutex mutex_;
    std::condition_variable_any changed_;
    std::queue<Task> tasks_;
    std::vector<std::jthread> threads_;  // last, so that they end before the rest goes
};

}  // namespace snip::recorder::gif
