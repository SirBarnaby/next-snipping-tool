#pragma once

#include "win/Clock.h"

#include <optional>
#include <utility>

namespace snip::capture {

// Some screens have no mouse pointer of their own, such as those over a USB dock and those of a remote
// desktop. There Windows draws it into the picture, and Desktop Duplication calls it invisible, although
// it shows. That is also so for a moment when the pointer has just come from another screen. So it takes
// a while to tell the two apart, and pictures from meanwhile may or may not have a pointer in them.
class DrawnPointer {
public:
    explicit DrawnPointer(Time patience) noexcept : patience_(patience) {}

    // With each look at the screen. `isHere` if Windows shows the pointer on it, and `isVisible` if the
    // duplication says so too.
    void look(bool isHere, bool isVisible, Time now) noexcept {
        if (isInPicture_) {
            return;
        }
        if (isVisible) {
            wasInPicture_ = false;
        }
        if (isVisible || !isHere) {
            since_.reset();
            return;
        }
        if (!since_) {
            since_ = now;
        }
        if (wasInPicture_ || now - *since_ >= patience_) {
            isInPicture_ = wasInPicture_ = true;
        }
    }
    [[nodiscard]] bool isInDoubt() const noexcept { return since_ && !isInPicture_; }
    // Stays like that until letGo(). Windows can change it in the middle, and then single pictures would
    // slip through.
    [[nodiscard]] bool isInPicture() const noexcept { return isInPicture_; }
    // Nobody looks any more. The next time there is no doubt, unless the pointer was seen as on any other
    // screen.
    void letGo() noexcept {
        isInPicture_ = false;
        since_.reset();
    }

private:
    Time patience_;
    std::optional<Time> since_;  // when the two began to say something different
    bool isInPicture_ = false;
    bool wasInPicture_ = false;
};

}  // namespace snip::capture
