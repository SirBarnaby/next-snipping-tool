#pragma once

#include "core/Rect.h"
#include "theme/Motion.h"

#include <chrono>

namespace snip {

// How a card lies: turned around its middle, in degrees that count as in Windows' own files. A tilt below 0
// takes its upper edge back, and a turn above 0 its left one.
struct CardPose {
    double tilt = 0;
    double turn = 0;
    double scale = 1;
    double opacity = 1;

    friend bool operator==(const CardPose&, const CardPose&) = default;
};

// On its way from one pose to another.
struct CardMotion {
    motion::Path tilt;
    motion::Path turn;
    motion::Path scale = motion::staysAt(1);
    motion::Path opacity = motion::staysAt(1);

    [[nodiscard]] CardPose at(motion::Since since) const noexcept;
    [[nodiscard]] motion::Length lasts() const noexcept;
};

// A card gives way where it is pressed, and comes back once it is let go. Windows' own notification turns by the
// same angles and as quickly, but always as if it were pressed at its upper left.
class CardSway {
public:
    using Time = std::chrono::nanoseconds;  // by any clock, as long as it is always the same one

    // Each says how it moves from now on, from wherever it is.
    const CardMotion& press(Point at, int width, int height, Time now) noexcept;  // `at` is from its corner
    const CardMotion& letGo(Time now) noexcept;
    // What it was clicked for is there, so it goes.
    const CardMotion& leave(Time now) noexcept;

    [[nodiscard]] CardPose pose(Time now) const noexcept { return motion_.at(now - since_); }
    // Until it lies still.
    [[nodiscard]] motion::Since left(Time now) const noexcept;

private:
    CardMotion motion_;
    Time since_{};
    bool isPressed_ = false;
};

}  // namespace snip
