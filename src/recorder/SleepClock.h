#pragma once

#include "win/Clock.h"

#include <windows.h>

#include <chrono>

namespace snip::recorder {

// How long the PC has slept since this was made. Good to about 16 ms.
class SleepClock {
public:
    [[nodiscard]] Time asleep() const noexcept { return sinceStart() - atFirst_; }

private:
    // One of these clocks goes on while the PC sleeps, the other one stands still.
    [[nodiscard]] static Time sinceStart() noexcept {
        ULONGLONG awake = 0;  // in units of 100 ns
        QueryUnbiasedInterruptTime(&awake);
        return std::chrono::milliseconds(GetTickCount64()) - Time(awake * 100);
    }

    Time atFirst_ = sinceStart();
};

}  // namespace snip::recorder
