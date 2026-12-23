#include "recorder/editor/PictureMaker.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace snip::recorder::editor {
namespace {

// How long it shows makes no difference to a picture.
bool looksTheSame(const ClipFrame& a, const ClipFrame& b) { return a.picture == b.picture && a.pointer == b.pointer; }

bool looksTheSame(const PictureMaker::Wanted& a, const PictureMaker::Wanted& b) {
    return looksTheSame(a.frame, b.frame) && a.before.has_value() == b.before.has_value() &&
           (!a.before || looksTheSame(*a.before, *b.before));
}

// The alpha of a recorded picture means nothing, but the window would take it for real.
void makeOpaque(Image& image) {
    const auto pixels = image.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        std::uint32_t pixel = 0;
        std::memcpy(&pixel, &pixels[i], sizeof pixel);
        pixel |= 0xFF000000;
        std::memcpy(&pixels[i], &pixel, sizeof pixel);
    }
}

}  // namespace

PictureMaker::PictureMaker(std::size_t kept, std::function<void()> made, std::function<void()> prepare)
    : kept_(kept), made_(std::move(made)) {
    worker_ = std::jthread([this, prepare = std::move(prepare)](const std::stop_token& stop) {
        if (prepare) {
            prepare();
        }
        work(stop);
    });
}

PictureMaker::~PictureMaker() = default;

void PictureMaker::want(const Look& look, std::vector<Wanted> pictures) {
    {
        const std::scoped_lock lock(mutex_);
        if (look != look_) {
            look_ = look;
            pictures_.clear();
        }
        wanted_ = std::move(pictures);
        ++uses_;
        for (const Wanted& each : wanted_) {
            if (Made* const made = findMade(each)) {
                made->used = uses_;
            }
        }
        const Made* const first = wanted_.empty() ? nullptr : findMade(wanted_.front());
        if (first && first->picture) {
            latest_ = first->picture;
        }
    }
    wake_.notify_all();
}

PictureMaker::Picture PictureMaker::find(const Wanted& wanted) {
    const std::scoped_lock lock(mutex_);
    const Made* const made = findMade(wanted);
    return made ? made->picture : nullptr;
}

PictureMaker::Picture PictureMaker::latest() {
    const std::scoped_lock lock(mutex_);
    return latest_;
}

PictureMaker::Made* PictureMaker::findMade(const Wanted& wanted) noexcept {
    const auto found = std::ranges::find_if(pictures_, [&](const Made& made) { return looksTheSame(made.what, wanted); });
    return found == pictures_.end() ? nullptr : &*found;
}

const PictureMaker::Wanted* PictureMaker::nextToMake() noexcept {
    const auto next = std::ranges::find_if(wanted_, [this](const Wanted& each) { return !findMade(each); });
    return next == wanted_.end() ? nullptr : &*next;
}

void PictureMaker::work(const std::stop_token& stop) {
    std::unique_lock lock(mutex_);
    while (wake_.wait(lock, stop, [this] { return nextToMake() != nullptr; }) && !stop.stop_requested()) {
        const Wanted wanted = *nextToMake();
        const Look look = look_;
        lock.unlock();
        Picture picture = make(look, wanted);
        lock.lock();
        if (look != look_) {
            continue;  // it would have the wrong size or part
        }
        if (picture) {
            latest_ = picture;
        }
        keep(wanted, std::move(picture));
        lock.unlock();
        made_();
        lock.lock();
    }
}

// Null if there was too little memory. It isn't tried again until it has left the strip.
PictureMaker::Picture PictureMaker::make(const Look& look, const Wanted& wanted) {
    try {
        if (!renderer_ || look != rendered_) {
            const Clip clip{.store = look.store, .frames = {}, .view = look.view};
            renderer_.emplace(clip, look.size.width, look.size.height);
            before_.reset();
            rendered_ = look;
        }
        auto picture = std::make_shared<Image>(renderer_->render(wanted.frame));
        if (wanted.before) {
            if (!before_) {
                const Clip clip{.store = look.store, .frames = {}, .view = look.view};
                before_.emplace(clip, look.size.width, look.size.height);
            }
            hideUnchanged(*picture, before_->render(*wanted.before), Unchanged);
        }
        makeOpaque(*picture);
        return picture;
    } catch (...) {
        renderer_.reset();
        return nullptr;
    }
}

void PictureMaker::keep(const Wanted& wanted, Picture picture) {
    if (pictures_.size() >= std::max(kept_, wanted_.size())) {
        pictures_.erase(std::ranges::min_element(pictures_, {}, &Made::used));
    }
    pictures_.push_back({.what = wanted, .picture = std::move(picture), .used = uses_});
}

}  // namespace snip::recorder::editor
