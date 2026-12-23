#pragma once

#include <windows.h>

#include <chrono>
#include <cstdint>

// The one clock for everything that is timed. It never jumps, and Windows dates pictures of the
// screen with it.
namespace snip {

using Time = std::chrono::nanoseconds;

[[nodiscard]] inline Time fromTicks(std::int64_t ticks) noexcept {
    static const std::int64_t perSecond = [] {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        return frequency.QuadPart;
    }();
    // Whole seconds apart, so the multiplication can't overflow.
    return std::chrono::seconds(ticks / perSecond) + Time(ticks % perSecond * 1'000'000'000 / perSecond);
}

[[nodiscard]] inline Time now() noexcept {
    LARGE_INTEGER ticks;
    QueryPerformanceCounter(&ticks);
    return fromTicks(ticks.QuadPart);
}

}  // namespace snip
