#pragma once

#include <atomic>
#include <cstdint>

namespace snip::recorder::gif {

// How many rows of a frame are painted. The next frame builds on them, and can paint a row as
// soon as this one is done with it.
class RowProgress {
public:
    void finishRows(std::uint32_t count) noexcept {
        done_.store(count, std::memory_order_release);
        done_.notify_all();
    }
    void waitForRows(std::uint32_t count) const noexcept {
        for (std::uint32_t done = done_.load(std::memory_order_acquire); done < count;
             done = done_.load(std::memory_order_acquire)) {
            done_.wait(done, std::memory_order_acquire);
        }
    }

private:
    std::atomic<std::uint32_t> done_ = 0;
};

}  // namespace snip::recorder::gif
