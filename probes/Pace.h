#pragma once

#include "Timing.h"

#include "win/Handle.h"

#include <windows.h>

#include <cstdint>

namespace probe {

// Waits for even points in time. An ordinary sleep can be 15 ms late.
class Pace {
public:
    Pace()
        : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_ALL_ACCESS)) {
        if (!timer_) {
            snip::throwLastError("CreateWaitableTimerEx");
        }
    }
    // Returns how much later than asked it is.
    double waitUntil(double ms) const {
        if (const double left = ms - toMs(ticks() - start_); left > 0) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>(left * 10000);
            SetWaitableTimer(timer_.get(), &due, 0, nullptr, nullptr, FALSE);
            WaitForSingleObject(timer_.get(), INFINITE);
        }
        return toMs(ticks() - start_) - ms;
    }

private:
    snip::Handle timer_;
    std::int64_t start_ = ticks();
};

}  // namespace probe
