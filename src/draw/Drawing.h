#pragma once

#include "draw/Sheet.h"
#include "editing/Settings.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace snip::draw {

// Everything that was done to a snip, so that it can be undone.
class Drawing {
public:
    // With `isChanged` the picture itself has changes that aren't saved yet.
    explicit Drawing(Extent picture, bool isChanged = false);

    [[nodiscard]] const Sheet& now() const noexcept { return steps_[current_]; }
    // As large as it is turned now.
    [[nodiscard]] Extent picture() const noexcept { return turnedSize(picture_, now().turns); }

    // For a mark that is about to come. No number is given twice, also not after an undo.
    [[nodiscard]] MarkId newId() noexcept { return ++lastId_; }

    // What is one step, however often it comes in a row: the same setting of the same marks, as when a slider is
    // dragged. Without a setting it is what the eraser rubs out.
    struct Series {
        std::optional<editing::Setting> setting;
        std::vector<MarkId> ids = {};

        friend bool operator==(const Series&, const Series&) = default;
    };

    // One step. What was undone before is gone after it, and a step that changes nothing is none. In a series
    // the sheet is the one from before it, so that what one value takes away the next one can bring back.
    void change(const std::function<void(Sheet&)>& edit, const std::optional<Series>& series = std::nullopt);
    // What comes next belongs to no series.
    void settle() noexcept { series_.reset(); }

    // ---- The usual ones ----

    void put(const marks::Marks& marks, const std::optional<Series>& series = std::nullopt);
    void remove(std::span<const MarkId> ids, const std::optional<Series>& series = std::nullopt);
    // Everything but the blurs, since something is hidden there.
    void eraseAll();
    // Only what lies on the picture.
    void cropTo(const Rect& area);
    void rotate();

    [[nodiscard]] bool canUndo() const noexcept { return current_ > 0; }
    [[nodiscard]] bool canRedo() const noexcept { return current_ + 1 < steps_.size(); }
    // Nothing happens if there is nothing to undo or redo.
    void undo() noexcept;
    void redo() noexcept;

    // The app has it like this now. More may have been drawn meanwhile.
    void saved(const Sheet& sheet) {
        saved_ = sheet;
        settle();  // so that an undo comes back to it
    }
    [[nodiscard]] bool isChanged() const noexcept { return saved_ != now(); }

private:
    Extent picture_;  // as it was snipped
    std::vector<Sheet> steps_;
    std::size_t current_ = 0;
    std::optional<Sheet> saved_;
    MarkId lastId_ = 0;
    std::optional<Series> series_;  // that can still go on, with the current step
};

}  // namespace snip::draw
