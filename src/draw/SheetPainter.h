#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "draw/Drawing.h"
#include "marks/MarkPainter.h"

#include <map>
#include <span>
#include <utility>
#include <vector>

namespace snip::draw {

// Draws what is on the sheet of one picture. A window keeps one, because getting ready takes longer than
// drawing. Only for one thread, on which COM must be initialized.
class SheetPainter {
public:
    // The picture has to stay for as long as this.
    explicit SheetPainter(const Image& picture);

    // What the sheet says, on the part of the picture that stays.
    [[nodiscard]] Image drawn(const Sheet& sheet);
    // All of the picture with these on it, for the screen: with the colors multiplied by their alpha. It stays
    // like that until the next time.
    [[nodiscard]] const Image& shown(std::span<const Piece> pieces);

    // With the room that its words take.
    [[nodiscard]] marks::Mark measured(marks::Mark mark) { return painter_.measured(std::move(mark)); }

private:
    void lay(const marks::Mark& mark);
    void lay(const Blur& blur, std::span<const Rect> all);

    const Image& picture_;
    bool isOpaque_;
    Image page_;  // the picture for the screen, if that is another one
    marks::MarkPainter painter_;
    std::map<marks::MarkId, std::pair<marks::Mark, marks::MarkPicture>> painted_;  // as each was the last time
    Image shown_;
    std::vector<Piece> pieces_;  // that it has
};

}  // namespace snip::draw
