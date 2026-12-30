#pragma once

#include "recorder/Clip.h"
#include "recorder/FrameClock.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace snip::recorder::editor {

// Which frame shows while a clip plays, over and over. Only works with the times it is given.
class Player {
public:
    using Time = FrameClock::Time;

    // Begins with that frame, which is a place in the clip's frames.
    void start(const Clip& clip, std::size_t frame, Time now);
    // The clip is another one now, and so are its times. The frame that shows has been there as long as
    // before. Needs to be playing.
    void goOn(const Clip& clip, std::size_t frame) { start(clip, frame, since_); }
    void stop() noexcept { steps_.clear(); }
    [[nodiscard]] bool isPlaying() const noexcept { return !steps_.empty(); }

    // Goes on to the frame that belongs to this moment. Needs to be playing.
    [[nodiscard]] std::size_t frameAt(Time now) noexcept;
    // When the next frame comes. Nothing if it isn't playing, or has only one frame.
    [[nodiscard]] std::optional<Time> nextFrame() const noexcept;

private:
    struct Step {
        std::size_t frame;
        Time lasts;
    };
    std::vector<Step> steps_;
    std::size_t place_ = 0;
    Time since_{0};  // when the frame at that place came
};

}  // namespace snip::recorder::editor
