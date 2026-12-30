#pragma once

#include "recorder/Clip.h"

#include <cstddef>
#include <vector>

namespace snip::recorder {

// The clip as it is now, and every step that led to it.
class EditHistory {
public:
    explicit EditHistory(Clip recorded);

    [[nodiscard]] const Clip& now() const noexcept { return steps_[current_]; }
    // As it was before the last step, or now if there is none.
    [[nodiscard]] const Clip& before() const noexcept { return steps_[current_ - (canUndo() ? 1 : 0)]; }
    // How many steps have led to it.
    [[nodiscard]] std::size_t count() const noexcept { return current_; }

    // Steps that were undone are gone after a new one. A change that changes nothing is no step.
    void change(Clip clip);
    // The last step comes out differently, as when a button is held down. False if that leaves
    // nothing of it, because the clip is as it was before.
    bool amend(Clip clip);

    [[nodiscard]] bool canUndo() const noexcept { return current_ > 0; }
    [[nodiscard]] bool canRedo() const noexcept { return current_ + 1 < steps_.size(); }
    // Nothing happens if there is nothing to undo or redo.
    void undo() noexcept;
    void redo() noexcept;

private:
    std::vector<Clip> steps_;
    std::size_t current_ = 0;
};

}  // namespace snip::recorder
