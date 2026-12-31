#pragma once

#include "core/Blur.h"
#include "core/Rect.h"
#include "marks/Mark.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace snip::draw {

// What lies on a snip: a mark, as on a GIF, or a place that nobody can read any more.
using Piece = std::variant<marks::Mark, Blur>;

// What is on a snip at one moment.
struct Sheet {
    std::vector<Piece> pieces;  // from the back to the front
    Rect crop;                  // the part of the picture that stays

    friend bool operator==(const Sheet&, const Sheet&) = default;
};

[[nodiscard]] marks::Marks marksOn(const Sheet& sheet);
[[nodiscard]] std::vector<Rect> blurredPlaces(std::span<const Piece> pieces);

// The one in front that shows there, as a place in the list. A mark can be taken from so far away.
[[nodiscard]] std::optional<std::size_t> pieceAt(const Sheet& sheet, double x, double y, double reach);
// The blur in front there, also if marks lie over it.
[[nodiscard]] std::optional<Blur> blurAt(const Sheet& sheet, double x, double y);
// Whether a later blur lies over the mark there.
[[nodiscard]] bool isHidden(const Sheet& sheet, marks::MarkId id, double x, double y);
// Whether later blurs lie over any of it, so that nobody can read all of it.
[[nodiscard]] bool isBlurred(std::span<const Piece> pieces, marks::MarkId id);

// Everything that was done to a snip, so that it can be undone. The snip itself never changes.
class Drawing {
public:
    // With `isChanged` the picture itself has changes that aren't saved yet.
    explicit Drawing(const Rect& picture, bool isChanged = false)
        : picture_(picture),
          steps_{{.pieces = {}, .crop = picture}},
          saved_(isChanged ? std::nullopt : std::optional(steps_[0])) {}

    [[nodiscard]] const Rect& picture() const noexcept { return picture_; }
    [[nodiscard]] const Sheet& now() const noexcept { return steps_[current_]; }

    // For a mark that is about to come. No number is given twice, also not after an undo.
    [[nodiscard]] marks::MarkId newId() noexcept { return ++lastId_; }

    // What can be done several times in a row and still is one step, as long as it is to the same marks.
    enum class Series : std::uint8_t { None, Nudge, Look };

    // Each of these is one step. What was undone before is gone after it. A step that changes
    // nothing is none.
    // The marks are new, or take the place of those with their numbers.
    void put(const marks::Marks& marks, Series series = Series::None);
    void remove(std::span<const marks::MarkId> ids);
    void remove(const Blur& blur);
    // Everything but the blurs, since something is hidden there.
    void eraseAll();
    // Before or behind everything else. Among each other they stay as they are.
    void bringToFront(std::span<const marks::MarkId> ids) { reorder(ids, true); }
    void sendToBack(std::span<const marks::MarkId> ids) { reorder(ids, false); }
    void cropTo(const Rect& area);
    // Only what lies on the picture.
    void blur(const Rect& area, std::uint64_t chance);

    [[nodiscard]] bool canUndo() const noexcept { return current_ > 0; }
    [[nodiscard]] bool canRedo() const noexcept { return current_ + 1 < steps_.size(); }
    // Nothing happens if there is nothing to undo or redo.
    void undo() noexcept;
    void redo() noexcept;

    // The app has it like this now. More may have been drawn meanwhile.
    void saved(const Sheet& sheet) {
        saved_ = sheet;
        series_ = Series::None;  // so that an undo comes back to it
    }
    [[nodiscard]] bool isChanged() const noexcept { return saved_ != now(); }

private:
    // False if it is the same as now.
    bool change(Sheet sheet);
    void reorder(std::span<const marks::MarkId> ids, bool toFront);

    Rect picture_;
    std::vector<Sheet> steps_;
    std::size_t current_ = 0;
    std::optional<Sheet> saved_;
    marks::MarkId lastId_ = 0;
    Series series_ = Series::None;  // that can still go on, with the current step
    std::vector<marks::MarkId> inSeries_;
};

}  // namespace snip::draw
