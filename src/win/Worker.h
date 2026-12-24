#pragma once

#include <windows.h>

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <stop_token>
#include <thread>
#include <utility>

namespace snip {

// A thread of its own for work that nobody waits for, one piece after the other.
class Worker {
public:
    Worker() : thread_([this](const std::stop_token& stop) { run(stop); }) {}
    // What is under way is finished, and the rest is dropped.
    ~Worker() = default;
    // The same, but it doesn't wait for a disk or a network that takes long to answer. Nothing can be
    // added afterwards.
    void giveUp() noexcept {
        thread_.request_stop();
        while (WaitForSingleObject(thread_.native_handle(), 50) == WAIT_TIMEOUT) {
            CancelSynchronousIo(thread_.native_handle());
        }
    }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    // From any thread.
    void add(std::function<void()> work) {
        {
            const std::scoped_lock lock(mutex_);
            waiting_.push_back(std::move(work));
        }
        changed_.notify_one();
    }

private:
    void run(const std::stop_token& stop) {
        for (;;) {
            std::function<void()> work;
            {
                std::unique_lock lock(mutex_);
                if (!changed_.wait(lock, stop, [this] { return !waiting_.empty(); })) {
                    return;
                }
                work = std::move(waiting_.front());
                waiting_.pop_front();
            }
            try {
                work();
            } catch (...) {
                // Out of memory, or the graphics chip was reset. The next one may still work.
            }
        }
    }

    std::mutex mutex_;
    std::condition_variable_any changed_;
    std::deque<std::function<void()>> waiting_;
    std::jthread thread_;  // last, so it ends before the rest goes
};

}  // namespace snip
