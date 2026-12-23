#include "app/ShownGif.h"

#include <mutex>
#include <utility>

namespace snip::app {

// Between the thread that plays and the one of the window. Only the newest picture counts.
struct ShownGif::Waiting {
    std::mutex mutex;
    std::shared_ptr<const Image> picture;
    ShownGif* gif = nullptr;  // null once it is gone. Only for the thread of the window
};

ShownGif::ShownGif(HWND window, Show show, Later later, bool isPaused)
    : show_(std::move(show)), later_(std::move(later)), seen_(window, [this] { update(); }), isPaused_(isPaused) {}

ShownGif::~ShownGif() {
    if (waiting_) {
        waiting_->gif = nullptr;
    }
}

void ShownGif::play(const std::filesystem::path& file) {
    gif_.reset();
    if (waiting_) {
        waiting_->gif = nullptr;  // pictures of the version before
    }
    waiting_ = std::make_shared<Waiting>();
    waiting_->gif = this;
    const auto isNew = [waiting = waiting_, later = later_](std::shared_ptr<const Image> picture) {
        const std::scoped_lock lock(waiting->mutex);
        if (!std::exchange(waiting->picture, std::move(picture))) {
            later([waiting] {
                if (waiting->gif) {
                    waiting->gif->take();
                }
            });
        }
    };
    gif_ = std::make_unique<recorder::PlayingGif>(file, isNew, !mayMove());
}

void ShownGif::take() {
    std::shared_ptr<const Image> picture;
    {
        const std::scoped_lock lock(waiting_->mutex);
        picture = std::exchange(waiting_->picture, nullptr);
    }
    seen_.look();
    show_(std::move(picture));  // the last step, since whoever gets it may be done with this
}

void ShownGif::setPaused(bool paused) {
    isPaused_ = paused;
    update();
}

void ShownGif::setResting(bool resting) {
    isResting_ = resting;
    update();
}

void ShownGif::update() {
    if (gif_) {
        mayMove() ? gif_->goOn() : gif_->pause();
    }
}

}  // namespace snip::app
