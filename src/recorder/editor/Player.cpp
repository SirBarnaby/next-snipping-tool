#include "recorder/editor/Player.h"

#include <algorithm>

namespace snip::recorder::editor {

void Player::start(const Clip& clip, std::size_t frame, Time now) {
    steps_.clear();
    for (const std::size_t each : clip.playOrder()) {
        steps_.push_back({.frame = each, .lasts = clip.frames[each].delay});
    }
    const auto first = std::ranges::find(steps_, frame, &Step::frame);
    place_ = first == steps_.end() ? 0 : static_cast<std::size_t>(first - steps_.begin());
    since_ = now;
}

std::size_t Player::frameAt(Time now) noexcept {
    // Whole rounds at once, in case the PC slept.
    Time round{0};
    for (const Step& step : steps_) {
        round += step.lasts;
    }
    since_ += std::max((now - since_) / round, Time::rep{0}) * round;
    while (now - since_ >= steps_[place_].lasts) {
        since_ += steps_[place_].lasts;
        place_ = (place_ + 1) % steps_.size();
    }
    return steps_[place_].frame;
}

std::optional<Player::Time> Player::nextFrame() const noexcept {
    return steps_.size() < 2 ? std::nullopt : std::optional(since_ + steps_[place_].lasts);
}

}  // namespace snip::recorder::editor
