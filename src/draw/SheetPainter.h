#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "draw/Sheet.h"
#include "marks/MarkPainter.h"

#include <map>
#include <utility>
#include <vector>

namespace snip::draw {

// Draws what is on the sheet of one picture. A window keeps one, because getting ready takes longer than
// drawing. Only for one thread, on which COM must be initialized.
class SheetPainter {
public:
    // The picture has to stay for as long as this.
    explicit SheetPainter(const Image& picture);

    // What the sheet says, as it is saved.
    [[nodiscard]] Image drawn(const Sheet& sheet);
    // All of the picture, turned so many times, with these marks on it. For the screen, so with the colors
    // multiplied by their alpha. It stays like that until the next time.
    [[nodiscard]] const Image& shown(int turns, const marks::Marks& marks);
    [[nodiscard]] bool isOpaque() const noexcept { return isOpaque_; }

    // With the room that its words take.
    [[nodiscard]] marks::Mark measured(marks::Mark mark) { return painter_.measured(std::move(mark)); }

private:
    [[nodiscard]] const Image& page(int turns);
    void lay(const marks::Mark& mark);
    void blur(const marks::Mark& mark, const std::vector<Rect>& blurs);
    void dim(const marks::Marks& marks, const Rect& part);

    const Image& picture_;
    bool isOpaque_;
    Image page_;      // the picture for the screen, if that is another one: see-through, or turned
    int turns_ = 0;   // of that one
    marks::MarkPainter painter_;
    std::map<marks::MarkId, std::pair<marks::Mark, marks::MarkPicture>> painted_;  // as each was the last time
    Image shown_;
    marks::Marks marks_;  // that it has
    int shownTurns_ = 0;
};

}  // namespace snip::draw
