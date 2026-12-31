#pragma once

#include "recorder/FrameClock.h"
#include "recorder/Hundredths.h"

#include <optional>

namespace snip::recorder {

// Decides when the bar can be seen and when it has to look at the clock again. A recording that
// fills the screen has no room for a bar, so there it only comes when it is needed.
class BarControl {
public:
    using Time = FrameClock::Time;

    // `updates` is how often in a second of the recording the numbers change.
    BarControl(bool fillsScreen, int updates, Time now);

    // While paused the bar is there, and nothing wakes it.
    void pause() noexcept;
    void resume() noexcept;
    // Whether a window in the area doesn't allow recording. That brings the bar back for as long
    // as it takes to read.
    void sayCannotRecordWindow(bool cannot, Time now) noexcept;
    // It doesn't go away under the pointer.
    void point(bool onBar, Time now) noexcept;

    [[nodiscard]] bool isVisible(Time now) const noexcept;
    [[nodiscard]] bool cannotRecordWindow() const noexcept { return cannotRecordWindow_; }

    // When something changes by itself: the next numbers, or the bar goes
    // away. `length` is how long the recording is now. Nothing while it is paused.
    [[nodiscard]] std::optional<Time> nextWake(Time now, Hundredths length) const noexcept;

private:
    [[nodiscard]] bool isGoing(Time now) const noexcept;

    bool fillsScreen_;
    Hundredths step_;  // from one update to the next
    bool paused_ = false;
    bool pointed_ = false;
    bool cannotRecordWindow_ = false;
    Time staysUntil_;
};

}  // namespace snip::recorder
