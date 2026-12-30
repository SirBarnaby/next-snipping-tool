#include "core/CardSway.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace snip {

namespace {

// Where on the card this is, from -1 at one edge to 1 at the other. Its outer third counts as the edge, so that a
// corner is easy to hit.
double partOf(int at, int length) noexcept {
    const double fromMiddle = length > 0 ? 2.0 * at / length - 1 : 0;
    return std::clamp(1.5 * fromMiddle, -1.0, 1.0);
}

// From where it lies to another pose. If it is still to go on for a while first, it only turns there after that.
CardMotion swayTo(const CardPose& from, const CardPose& to, motion::Length goesOn, const CardPose& turnsAt) noexcept {
    const auto way = [&](double here, double turn, double there) {
        return motion::Path{here, {goesOn, turn}, {goesOn + motion::card::Sways, there}};
    };
    return {.tilt = way(from.tilt, turnsAt.tilt, to.tilt),
            .turn = way(from.turn, turnsAt.turn, to.turn),
            .scale = way(from.scale, turnsAt.scale, to.scale),
            .opacity = way(from.opacity, turnsAt.opacity, to.opacity)};
}

CardMotion swayTo(const CardPose& from, const CardPose& to) noexcept {
    return swayTo(from, to, {}, from);
}

}  // namespace

CardPose CardMotion::at(motion::Since since) const noexcept {
    return {.tilt = motion::at(tilt, since), .turn = motion::at(turn, since), .scale = motion::at(scale, since), .opacity = motion::at(opacity, since)};
}

motion::Length CardMotion::lasts() const noexcept {
    return std::max({tilt.lasts(), turn.lasts(), scale.lasts(), opacity.lasts()});
}

const CardMotion& CardSway::press(Point at, int width, int height, Time now) noexcept {
    const double across = partOf(at.x, width);
    const double down = partOf(at.y, height);
    const double fromMiddle = std::max(std::abs(across), std::abs(down));
    const CardPose given{.tilt = motion::card::Tilt * down,
                         .turn = -motion::card::Turn * across,
                         .scale = std::lerp(motion::card::Middle, 1.0, fromMiddle)};
    motion_ = swayTo(pose(now), given);
    since_ = now;
    isPressed_ = true;
    return motion_;
}

const CardMotion& CardSway::letGo(Time now) noexcept {
    const auto pressedFor = std::chrono::duration_cast<motion::Length>(now - since_);
    const bool isTooSoon = std::exchange(isPressed_, false) && pressedFor < motion::card::LeastPress;
    const motion::Length goesOn = isTooSoon ? motion::card::LeastPress - pressedFor : motion::Length{};
    motion_ = swayTo(pose(now), {}, goesOn, pose(now + goesOn));
    since_ = now;
    return motion_;
}

const CardMotion& CardSway::leave(Time now) noexcept {
    motion_ = swayTo(pose(now), {});
    motion_.scale = motion::card::ClickedShrinks.startingAt(motion_.scale.from);
    motion_.opacity = motion::card::ClickedFades.startingAt(motion_.opacity.from);
    since_ = now;
    isPressed_ = false;
    return motion_;
}

motion::Since CardSway::left(Time now) const noexcept {
    return std::max<motion::Since>(motion_.lasts() - (now - since_), {});
}

}  // namespace snip
