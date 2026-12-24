#include "view/SnipPicture.h"

namespace snip::view {

bool SnipPicture::settle() {
    return isWanted_ && newest_ && !std::exchange(isReady_, true);
}

void SnipPicture::fix(const std::function<capture::Pointer()>& pointerNow) {
    const bool isNow = [&] {
        const std::scoped_lock lock(mutex_);
        isWanted_ = true;
        if (!newest_ && pointerNow) {
            pointer_ = pointerNow();
            isPointerFixed_ = true;
        }
        return settle();
    }();
    if (isNow) {
        ready_();
    }
}

std::shared_ptr<const capture::ScreenPicture> SnipPicture::picture() const {
    const std::scoped_lock lock(mutex_);
    return isReady_ ? newest_ : nullptr;
}

capture::Pointer SnipPicture::pointer() const {
    const std::scoped_lock lock(mutex_);
    return pointer_;
}

void SnipPicture::take(const capture::Frame& frame) noexcept {
    const bool isNow = [&] {
        const std::scoped_lock lock(mutex_);
        if (!isReady_) {
            newest_ = frame.picture;
            if (!isPointerFixed_) {
                pointer_ = frame.pointer;
            }
        }
        return settle();
    }();
    if (isNow) {
        ready_();
    }
}

Time SnipPicture::nextLook(Time now) noexcept {
    const std::scoped_lock lock(mutex_);
    return isReady_ ? now + std::chrono::hours(1) : now;
}

void SnipPicture::lost(capture::Loss) noexcept {
    // What was seen before is older than the change that made Windows take the screen away, such
    // as a full-screen game that started. The next one is right.
    const std::scoped_lock lock(mutex_);
    if (!isReady_) {
        newest_.reset();
    }
}

}  // namespace snip::view
