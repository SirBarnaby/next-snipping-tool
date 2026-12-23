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
    // One of these clocks goes on while the PC sleeps, the other one stands still. A thread that
    // is held up between reading them would take that for sleep, so then it reads them again.
    [[nodiscard]] static Time sinceStart() noexcept {
        constexpr ULONGLONG OneTick = 16;
        ULONGLONG before = 0;
        ULONGLONG after = 0;
        ULONGLONG awake = 0;  // in units of 100 ns
        do {
            before = GetTickCount64();
            QueryUnbiasedInterruptTime(&awake);
            after = GetTickCount64();
        } while (after - before > OneTick);
        return std::chrono::milliseconds(after) - Time(awake * 100);
    }

    Time atFirst_ = sinceStart();
};

}  // namespace snip::recorder
