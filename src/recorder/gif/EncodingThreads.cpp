#include "recorder/gif/EncodingThreads.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace snip::recorder::gif {

std::size_t EncodingThreads::countFor(std::size_t cores) noexcept {
    return std::max<std::size_t>(cores, 3) - 1;
}

EncodingThreads::EncodingThreads(std::size_t count, const std::function<void()>& prepareThread)
    : mostWorking_(std::max<std::size_t>(count, 1)) {
    const std::size_t atLeastOne = mostWorking_;
    threads_.reserve(atLeastOne);
    for (std::size_t i = 0; i < atLeastOne; ++i) {
        // Made here, so that whoever starts a recording hears it if there is no memory left.
        auto encoder = std::make_unique<FrameEncoder>();
        threads_.emplace_back([this, prepareThread, encoder = std::move(encoder)](const std::stop_token& stop) {
            if (prepareThread) {
                prepareThread();
            }
            run(*encoder, stop);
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

void EncodingThreads::leaveRoom(bool leaves) {
    {
        const std::scoped_lock lock(mutex_);
        mostWorking_ = leaves ? std::max<std::size_t>((count() + 1) / 2, 2) : count();
    }
    changed_.notify_all();
}

void EncodingThreads::run(FrameEncoder& encoder, const std::stop_token& stop) {
    while (true) {
        Task task;
        {
            std::unique_lock lock(mutex_);
            if (!changed_.wait(lock, stop, [this] { return !tasks_.empty() && working_ < mostWorking_; })) {
                return;
            }
            task = std::move(tasks_.front());
            tasks_.pop();
            ++working_;
        }
        task(encoder);
        const std::scoped_lock lock(mutex_);
        --working_;  // and on to the next one, so nobody else has to be woken
    }
}

}  // namespace snip::recorder::gif
