#pragma once

#include "recorder/gif/ColorCounter.h"
#include "recorder/gif/GifFormat.h"
#include "recorder/gif/LzwPacker.h"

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
    // What a thread keeps from one frame to the next, because it is big.
    struct Workspace {
        ColorCounter colors;
        ValueDistances distances;
        LzwPacker packer;
    };
    using Work = std::function<Bytes(Workspace&)>;

    // `prepareThread` runs first on each thread, to set its name and priority.
    explicit EncodingThreads(std::size_t count, const std::function<void()>& prepareThread = {});
    ~EncodingThreads();

    EncodingThreads(const EncodingThreads&) = delete;
    EncodingThreads& operator=(const EncodingThreads&) = delete;
    EncodingThreads(EncodingThreads&&) = delete;
    EncodingThreads& operator=(EncodingThreads&&) = delete;

    [[nodiscard]] std::future<Bytes> start(Work work);
    [[nodiscard]] std::size_t count() const noexcept { return threads_.size(); }

private:
    using Task = std::packaged_task<Bytes(Workspace&)>;

    void run(const std::stop_token& stop);

    std::mutex mutex_;
    std::condition_variable_any changed_;
    std::queue<Task> tasks_;
    std::vector<std::jthread> threads_;  // last, so that they end before the rest goes
};

}  // namespace snip::recorder::gif
