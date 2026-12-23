#pragma once

#include "core/Rect.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace snip::draw {

// A line drawn on a snip. The window knows what it looks like.
using StrokeNumber = std::uint32_t;

// What is on a snip at one moment.
struct Sheet {
    std::vector<StrokeNumber> strokes;  // from the back to the front
    Rect crop;                          // the part of the picture that stays

    friend bool operator==(const Sheet&, const Sheet&) = default;
};

// Everything that was done to a snip, so that it can be undone. The snip itself never changes,
// and neither does a stroke: it is there or not.
class Drawing {
public:
    // With `isChanged` the picture itself has changes that aren't saved yet.
    explicit Drawing(const Rect& picture, bool isChanged = false)
        : picture_(picture),
          steps_{{.strokes = {}, .crop = picture}},
          saved_(isChanged ? std::nullopt : std::optional(steps_[0])) {}

    [[nodiscard]] const Rect& picture() const noexcept { return picture_; }
    [[nodiscard]] const Sheet& now() const noexcept { return steps_[current_]; }

    // Each of these is one step. What was undone before is gone after it. A step that changes
    // nothing is none.
    void add(std::span<const StrokeNumber> strokes);
    void erase(std::span<const StrokeNumber> strokes);
    void eraseAll();
    void cropTo(const Rect& area);

    [[nodiscard]] bool canUndo() const noexcept { return current_ > 0; }
    [[nodiscard]] bool canRedo() const noexcept { return current_ + 1 < steps_.size(); }
    // Nothing happens if there is nothing to undo or redo.
    void undo() noexcept;
    void redo() noexcept;

    // The app has it like this now. More may have been drawn meanwhile.
    void saved(const Sheet& sheet) { saved_ = sheet; }
    [[nodiscard]] bool isChanged() const noexcept { return saved_ != now(); }

private:
    void change(Sheet sheet);

    Rect picture_;
    std::vector<Sheet> steps_;
    std::size_t current_ = 0;
    std::optional<Sheet> saved_;
};

}  // namespace snip::draw
