#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <mutex>
#include <vector>

namespace snip::recorder {

// For threads that work on GIFs and small pictures: those can wait, whatever else runs on the PC
// can't.
inline void workInTheBackground() noexcept { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }

// For the threads that read and store the pictures of a recording. They are soon done each time, and if they
// had to wait for a program that keeps all cores busy, the GIF would have gaps.
inline void workBeforeOthers() noexcept { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL); }

// As in the background, but only until somebody waits for the GIF. While other programs keep all cores busy,
// Windows hardly ever lets such threads run, and a GIF of a second took half a minute to finish.
class BackgroundThreads {
public:
    // For each of the threads, first of all. It must end before this goes.
    void join() {
        Handle thread(OpenThread(THREAD_SET_LIMITED_INFORMATION, FALSE, GetCurrentThreadId()));
        if (!thread) {
            return;  // it couldn't be hurried later
        }
        const std::scoped_lock lock(mutex_);
        SetThreadPriority(thread.get(), priority());
        threads_.push_back(std::move(thread));
    }
    // From any thread.
    void hurry(bool isAwaited) noexcept {
        const std::scoped_lock lock(mutex_);
        isAwaited_ = isAwaited;
        for (const Handle& thread : threads_) {
            SetThreadPriority(thread.get(), priority());
        }
    }

private:
    [[nodiscard]] int priority() const noexcept { return isAwaited_ ? THREAD_PRIORITY_NORMAL : THREAD_PRIORITY_BELOW_NORMAL; }

    std::mutex mutex_;
    std::vector<Handle> threads_;
    bool isAwaited_ = false;
};

}  // namespace snip::recorder
