#include "recorder/EditHistory.h"

#include <utility>

namespace snip::recorder {

EditHistory::EditHistory(Clip recorded) { steps_.push_back(std::move(recorded)); }

void EditHistory::change(Clip clip) {
    if (clip == now()) {
        return;
    }
    steps_.resize(current_ + 1);
    steps_.push_back(std::move(clip));
    ++current_;
}

bool EditHistory::amend(Clip clip) {
    steps_.resize(current_ + 1);
    if (canUndo() && clip == steps_[current_ - 1]) {
        steps_.pop_back();
        --current_;
        return false;
    }
    steps_[current_] = std::move(clip);
    return true;
}

void EditHistory::undo() noexcept {
    if (canUndo()) {
        --current_;
    }
}

void EditHistory::redo() noexcept {
    if (canRedo()) {
        ++current_;
    }
}

}  // namespace snip::recorder
