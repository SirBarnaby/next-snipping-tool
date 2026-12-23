#include "recorder/BarControl.h"

#include <algorithm>
#include <chrono>

namespace snip::recorder {
namespace {

constexpr BarControl::Time AfterStart = std::chrono::seconds{2};
constexpr BarControl::Time ToRead = std::chrono::seconds{5};  // as long as Windows shows its own

}  // namespace

BarControl::BarControl(bool fillsScreen, Time now) : fillsScreen_(fillsScreen), staysUntil_(now + AfterStart) {}

void BarControl::pause() noexcept { paused_ = true; }

// The pointer is still on the button then, but the person wants to see the screen.
void BarControl::resume() noexcept {
    paused_ = false;
    pointed_ = false;
}

void BarControl::sayCannotRecordWindow(bool cannot, Time now) noexcept {
    if (cannot && !cannotRecordWindow_) {
        staysUntil_ = std::max(staysUntil_, now + ToRead);
    }
    cannotRecordWindow_ = cannot;
}

void BarControl::point(bool onBar, Time now) noexcept {
    if (pointed_ && !onBar) {
        staysUntil_ = std::max(staysUntil_, now + AfterStart);
    }
    pointed_ = onBar;
}

bool BarControl::isVisible(Time now) const noexcept {
    return !fillsScreen_ || paused_ || pointed_ || now < staysUntil_;
}

std::optional<BarControl::Time> BarControl::nextWake(Time now, Hundredths length) const noexcept {
    if (paused_) {
        return std::nullopt;
    }
    constexpr Hundredths Second = std::chrono::seconds{1};
    const Time nextSecond = now + (Second - length % Second);
    return isGoing(now) ? std::min(nextSecond, staysUntil_) : nextSecond;
}

bool BarControl::isGoing(Time now) const noexcept { return fillsScreen_ && !pointed_ && now < staysUntil_; }

}  // namespace snip::recorder
