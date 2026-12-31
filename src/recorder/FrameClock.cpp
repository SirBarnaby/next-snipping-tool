#include "recorder/FrameClock.h"

#include <algorithm>

namespace snip::recorder {
namespace {

// A screen slower than this shows each picture for longer than a GIF's smallest unit of time.
constexpr FrameClock::Time SlowRedraw = Hundredths{1};

}  // namespace

FrameClock::FrameClock(Hundredths step, Time redraw, Time now)
    : step_(std::max(step, ShortestDelay)), screenIsSlow_(redraw > SlowRedraw), started_(now) {}

void FrameClock::setRedraw(Time redraw) noexcept { screenIsSlow_ = redraw > SlowRedraw; }

FrameClock::Time FrameClock::nextLook(Time now) const {
    if (now < started_) {
        return started_;
    }
    return started_ + ((now - started_) / step_ + 1) * step_;
}

// On a slow screen the picture has often been there for a while when we look. Taking the time
// we looked would make even movement stutter, because the wait differs from look to look. On a
// fast screen the wait is too short to matter, and the even times of the looks are better.
Hundredths FrameClock::startFrame(Time looked, std::optional<Time> appeared) {
    if (!latestFrame_) {
        latestFrame_ = Hundredths::zero();
        return *latestFrame_;
    }
    const Time time = screenIsSlow_ && appeared ? std::min(*appeared, looked) : looked;
    latestFrame_ = std::max(std::chrono::round<Hundredths>(recorded(time)),
                            *latestFrame_ + ShortestDelay);
    return *latestFrame_;
}

void FrameClock::pause(Time now) {
    if (!paused_) {
        recordedBefore_ = recorded(now);
        started_ = now;
        paused_ = true;
    }
}

void FrameClock::resume(Time now) {
    if (paused_) {
        started_ = now;
        paused_ = false;
    }
}

Hundredths FrameClock::lengthAt(Time now) const {
    const Hundredths atLeast = latestFrame_.value_or(Hundredths::zero()) + ShortestDelay;
    return std::max(std::chrono::round<Hundredths>(recorded(now)), atLeast);
}

FrameClock::Time FrameClock::recorded(Time time) const {
    if (paused_) {
        return recordedBefore_;
    }
    return recordedBefore_ + std::max(time - started_, Time::zero());
}

}  // namespace snip::recorder
