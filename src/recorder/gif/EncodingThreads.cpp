#include "recorder/gif/EncodingThreads.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace snip::recorder::gif {

std::size_t EncodingThreads::countFor(std::size_t cores) noexcept {
    return std::max<std::size_t>(cores / 2, 2);
}

EncodingThreads::EncodingThreads(std::size_t count, const std::function<void()>& prepareThread) {
    threads_.reserve(count);
    for (std::size_t i = 0; i < std::max<std::size_t>(count, 1); ++i) {
        threads_.emplace_back([this, prepareThread](const std::stop_token& stop) {
            if (prepareThread) {
                prepareThread();
            }
            run(stop);
        });
    }
}

std::future<Bytes> EncodingThreads::start(FrameTask frame) {
    Task task([frame = std::move(frame)](FrameEncoder& encoder) { return encoder.encode(frame); });
    auto result = task.get_future();
    {
        const std::scoped_lock lock(mutex_);
        tasks_.push(std::move(task));
    }
    changed_.notify_one();
    return result;
}

void EncodingThreads::run(const std::stop_token& stop) {
    const auto encoder = std::make_unique<FrameEncoder>();
    while (true) {
        Task task;
        {
            std::unique_lock lock(mutex_);
            if (!changed_.wait(lock, stop, [this] { return !tasks_.empty(); })) {
                return;
            }
            task = std::move(tasks_.front());
            tasks_.pop();
        }
        task(*encoder);
    }
}

}  // namespace snip::recorder::gif
