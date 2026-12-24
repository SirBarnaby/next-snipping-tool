#pragma once

#include "core/Rect.h"
#include "draw/Marks.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace snip::draw {

// A line drawn on a snip. The window knows what it looks like.
using StrokeNumber = std::uint32_t;

using Mark = std::variant<StrokeNumber, Blur, Words>;

// What is on a snip at one moment.
struct Sheet {
    std::vector<Mark> marks;  // from the back to the front
    Rect crop;                // the part of the picture that stays

    friend bool operator==(const Sheet&, const Sheet&) = default;
};

[[nodiscard]] std::vector<Rect> blurredPlaces(const Sheet& sheet);

// Without this mark, or the last one of several that look the same.
[[nodiscard]] Sheet without(Sheet sheet, const Mark& mark);

// The order in which a sheet is drawn, on the screen and into the file, as places in its list. The
// blurs and what lies at least partly under a later one are the ground. Everything else lies above
// all of that: first the strokes, and then the words.
struct Layers {
    std::vector<std::size_t> ground;
    std::vector<std::size_t> strokes;
    std::vector<std::size_t> words;
};
[[nodiscard]] Layers layersOf(const Sheet& sheet, const std::function<Rect(const Mark& mark)>& boundsOf);

// Everything that was done to a snip, so that it can be undone. The snip itself never changes,
// and neither does a stroke: it is there or not.
class Drawing {
public:
    // With `isChanged` the picture itself has changes that aren't saved yet.
    explicit Drawing(const Rect& picture, bool isChanged = false)
        : picture_(picture),
          steps_{{.marks = {}, .crop = picture}},
          saved_(isChanged ? std::nullopt : std::optional(steps_[0])) {}

    [[nodiscard]] const Rect& picture() const noexcept { return picture_; }
    [[nodiscard]] const Sheet& now() const noexcept { return steps_[current_]; }

    // Each of these is one step. What was undone before is gone after it. A step that changes
    // nothing is none.
    void add(std::span<const StrokeNumber> strokes);
    void erase(std::span<const StrokeNumber> strokes);
    // Everything but the blurs, since something is hidden there.
    void eraseAll();
    void cropTo(const Rect& area);
    // Only what lies on the picture.
    void blur(const Rect& area, std::uint64_t chance);
    // Without any words there is nothing to write.
    void write(Words words);
    // Takes out one of the marks, whatever came after it. Nothing happens if it isn't there any more.
    void remove(const Mark& mark);
    // The new words lie above everything, as if they were just written.
    void rewrite(const Words& before, Words words);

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
