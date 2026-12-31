#include "recorder/editor/PictureMaker.h"

#include <algorithm>
#include <ranges>
#include <utility>

namespace snip::recorder::editor {
namespace {

// How long it shows makes no difference to a picture.
bool looksTheSame(const ClipFrame& a, const ClipFrame& b) {
    const bool haveSameMarks = a.marks == b.marks || (a.marks && b.marks && *a.marks == *b.marks);
    return a.picture == b.picture && a.pointer == b.pointer && haveSameMarks;
}

bool looksTheSame(const PictureMaker::Wanted& a, const PictureMaker::Wanted& b) {
    return looksTheSame(a.frame, b.frame) && a.before.has_value() == b.before.has_value() &&
           (!a.before || looksTheSame(*a.before, *b.before));
}

// The same but for the marks.
bool isAlikeWithoutMarks(const PictureMaker::Look& a, const PictureMaker::Look& b) {
    return a.store == b.store && a.view == b.view && a.size == b.size && a.palette == b.palette;
}

// The same but for the colors.
bool isAlikeWithoutColors(const PictureMaker::Look& a, const PictureMaker::Look& b) {
    View view = a.view;
    view.colors = b.view.colors;
    return a.store == b.store && a.marks == b.marks && view == b.view && a.size == b.size;
}

// Whether the marks of that frame are the same in both, one over the other in the same order.
bool looksTheSame(const MarkIds& shown, const std::vector<ClipMark>& a, const std::vector<ClipMark>& b) {
    if (!shown) {
        return true;
    }
    const auto areShown = std::views::filter([&shown](const ClipMark& each) { return isIn(shown, each.mark.id); });
    return std::ranges::equal(a | areShown, b | areShown);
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
            forgetOther(look);
            look_ = look;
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

// A mark changes only the pictures that show it.
void PictureMaker::forgetOther(const Look& next) {
    if (!isAlikeWithoutMarks(next, look_)) {
        pictures_.clear();
        return;
    }
    std::erase_if(pictures_, [&](const Made& made) {
        return !looksTheSame(made.what.frame.marks, look_.marks, next.marks) ||
               (made.what.before && !looksTheSame(made.what.before->marks, look_.marks, next.marks));
    });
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
        keep(wanted, picture);
        // Meanwhile somebody may have gone back to one that was made before.
        const Made* const first = wanted_.empty() ? nullptr : findMade(wanted_.front());
        if (picture && (!first || first->picture == picture)) {
            latest_ = std::move(picture);
        }
        lock.unlock();
        made_();
        lock.lock();
    }
}

void PictureMaker::getReadyFor(const Look& look) {
    if (renderer_ && look == rendered_) {
        return;
    }
    if (renderer_ && isAlikeWithoutColors(look, rendered_)) {
        for (auto* const each : {&renderer_, &before_}) {
            if (*each) {
                (*each)->setColors(look.view.colors);
            }
        }
    } else {
        renderer_.emplace(Clip{.store = look.store, .frames = {}, .marks = look.marks, .view = look.view}, look.size);
        before_.reset();
        reducer_.reset();
    }
    if (look.palette != rendered_.palette) {
        reducer_.reset();
    }
    rendered_ = look;
}

// Null if there was too little memory. It isn't tried again until it has left the strip.
PictureMaker::Picture PictureMaker::make(const Look& look, const Wanted& wanted) {
    try {
        getReadyFor(look);
        auto picture = std::make_shared<Image>(renderer_->render(wanted.frame));
        if (wanted.before) {
            if (!before_) {
                before_.emplace(Clip{.store = look.store, .frames = {}, .marks = look.marks, .view = look.view}, look.size);
            }
            hideUnchanged(*picture, before_->render(*wanted.before), Unchanged, look.view.colors.ignored);
            reducer_.reset();  // it doesn't know this one
        } else if (look.palette) {
            if (!reducer_) {
                reducer_.emplace(look.palette);
            }
            reducer_->reduce(*picture, renderer_->changed());
        }
        return picture;
    } catch (...) {
        renderer_.reset();  // and with it all the others, the next time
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
