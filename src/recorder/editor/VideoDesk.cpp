#include "recorder/editor/VideoDesk.h"

#include <utility>

namespace snip::recorder::editor {

VideoDesk::VideoDesk(Save save, std::function<void(std::function<void()>)> later, Tell tell)
    : save_(std::move(save)), later_(std::move(later)), tell_(std::move(tell)) {}

void VideoDesk::save(const Clip& clip, const std::wstring& file) {
    {
        const std::scoped_lock lock(mutex_);
        orders_.push_back({.clip = clip, .file = file});
    }
    changed_.notify_one();
    if (!worker_.joinable()) {
        worker_ = std::jthread([this](const std::stop_token& stop) { work(stop); });
    }
}

void VideoDesk::work(const std::stop_token& stop) {
    while (true) {
        std::unique_lock lock(mutex_);
        if (!changed_.wait(lock, stop, [this] { return !orders_.empty(); }) || stop.stop_requested()) {
            return;
        }
        const Order order = std::move(orders_.front());
        orders_.pop_front();
        lock.unlock();
        std::exception_ptr failure;
        try {
            save_(order.clip, order.file);
        } catch (...) {
            failure = std::current_exception();
        }
        later_([this, file = order.file, failure] { tell_(file, failure); });
    }
}

}  // namespace snip::recorder::editor
