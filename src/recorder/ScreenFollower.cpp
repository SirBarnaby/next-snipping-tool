#include "recorder/ScreenFollower.h"

#include <algorithm>
#include <exception>
#include <optional>
#include <stdexcept>
#include <utility>

namespace snip::recorder {

Rect partOfPicture(const Rect& area, const Rect& screen) {
    if (area.empty() || area.intersected(screen) != area) {
        throw std::invalid_argument("The recorded area isn't on the screen");
    }
    return area.moved(-screen.left, -screen.top);
}

ScreenFollower::ScreenFollower(Recorder& recorder, const Rect& part, const Rect& screen, ReadPart read,
                               std::function<bool()> isLocked)
    : recorder_(recorder),
      screen_(screen),
      part_(part),
      pointers_(part),
      read_(std::make_shared<const ReadPart>(std::move(read))),
      isLocked_(std::move(isLocked)) {}

void ScreenFollower::take(const capture::Frame& frame) noexcept {
    // In another place the area shows something else, and with another size nothing is where it
    // was. So nothing of such a picture is recorded.
    if (frame.picture->screen != screen_) {
        recorder_.endUnseen(RecordingEnd::ScreenChanged);
        return;
    }
    // The lock screen can be captured, and it can be there before Windows says that the PC is
    // locked. It is nobody's business in a GIF.
    if (std::exchange(wasLost_, false) && isLocked_()) {
        wasLost_ = true;
        recorder_.endUnseen(RecordingEnd::Locked);
        return;
    }
    try {
        std::optional<Time> appeared;
        Recorder::ReadPicture read;
        if (frame.pictureChanged && std::ranges::any_of(frame.changed, [this](const Rect& where) {
                return !where.intersected(part_).empty();
            })) {
            appeared = frame.picture->appeared;
            read = [read = read_, part = part_, picture = frame.picture](Image reuse) {
                return (*read)(*picture, part, std::move(reuse));
            };
        }
        recorder_.look(appeared, pointers_.placeOf(frame.pointer), std::move(read));
    } catch (...) {  // no memory
        recorder_.fail(std::current_exception());
    }
}

void ScreenFollower::lost(capture::Loss loss) noexcept {
    wasLost_ = true;
    if (loss == capture::Loss::Graphics) {
        recorder_.fail(std::make_exception_ptr(std::runtime_error("The graphics chip was reset")));
    } else {
        recorder_.lose();
    }
}

}  // namespace snip::recorder
