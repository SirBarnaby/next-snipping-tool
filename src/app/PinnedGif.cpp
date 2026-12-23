#include "app/PinnedGif.h"

#include <mutex>
#include <utility>

namespace snip::app {

// Between the thread that plays and the one of the window. Only the newest picture counts.
struct PinnedGif::Waiting {
    std::mutex mutex;
    std::shared_ptr<const Image> picture;
    PinnedGif* gif = nullptr;  // null once it is gone. Only for the thread of the window
};

PinnedGif::PinnedGif(ui::PinWindow& window, Later later, bool isPaused)
    : window_(window), later_(std::move(later)), seen_(window.window(), [this] { update(); }), isPaused_(isPaused) {}

PinnedGif::~PinnedGif() {
    if (waiting_) {
        waiting_->gif = nullptr;
    }
}

void PinnedGif::play(const std::filesystem::path& file) {
    gif_.reset();
    if (waiting_) {
        waiting_->gif = nullptr;  // pictures of the version before
    }
    waiting_ = std::make_shared<Waiting>();
    waiting_->gif = this;
    hasStarted_ = false;
    gif_ = std::make_unique<recorder::PlayingGif>(file, [waiting = waiting_, later = later_](std::shared_ptr<const Image> picture) {
        const std::scoped_lock lock(waiting->mutex);
        if (!std::exchange(waiting->picture, std::move(picture))) {
            later([waiting] {
                if (waiting->gif) {
                    waiting->gif->show();
                }
            });
        }
    });
}

void PinnedGif::show() {
    std::shared_ptr<const Image> picture;
    {
        const std::scoped_lock lock(waiting_->mutex);
        picture = std::exchange(waiting_->picture, nullptr);
    }
    window_.setPicture(std::move(picture));
    seen_.look();
    // Even one that is paused shows its first picture, which can be another than before.
    if (!std::exchange(hasStarted_, true)) {
        update();
    }
}

void PinnedGif::setPaused(bool paused) {
    isPaused_ = paused;
    update();
}

void PinnedGif::setResting(bool resting) {
    isResting_ = resting;
    update();
}

void PinnedGif::update() {
    if (!gif_ || !hasStarted_) {
        return;
    }
    if (isPaused_ || isResting_ || !seen_.isSeen()) {
        gif_->pause();
    } else {
        gif_->goOn();
    }
}

}  // namespace snip::app
