#pragma once

#include "recorder/Hundredths.h"

#include <chrono>
#include <optional>

namespace snip::recorder {

// Decides when to look at the screen, and at what time of the GIF each picture belongs.
//
// The GIF gets the same pictures at the same times on every screen, so the screen's own rate
// is never used to count time.
class FrameClock {
public:
    // Times of any clock that never jumps, all from the same one.
    using Time = std::chrono::nanoseconds;

    // Looks every `step`, starting now. `redraw` is how long the screen shows one picture.
    FrameClock(Hundredths step, Time redraw, Time now);

    // The first time to look that is still to come.
    [[nodiscard]] Time nextLook(Time now) const;

    // The start of a frame, counted from the start of the GIF. `appeared` is when the screen
    // began to show the picture, or nothing if only the pointer moved.
    [[nodiscard]] Hundredths startFrame(Time looked, std::optional<Time> appeared);

    // The recording goes on with another screen.
    void setRedraw(Time redraw) noexcept;

    // Time stands still between the two.
    void pause(Time now);
    void resume(Time now);

    // How long the GIF is if it ends now.
    [[nodiscard]] Hundredths lengthAt(Time now) const;

private:
    [[nodiscard]] Time recorded(Time time) const;

    Time step_;
    bool screenIsSlow_;
    Time started_;               // when the recording started or went on
    Time recordedBefore_{0};     // what was recorded until then
    bool paused_ = false;
    std::optional<Hundredths> latestFrame_;
};

}  // namespace snip::recorder
