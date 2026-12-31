#include "Check.h"
#include "core/CropFrame.h"
#include "draw/Drawing.h"

#include <algorithm>
#include <array>
#include <optional>
#include <variant>
#include <vector>

using namespace snip;
using namespace snip::draw;

namespace {

constexpr Rect Picture{0, 0, 400, 300};

marks::Mark box(marks::MarkId id, const Rect& at) {
    return {.id = id, .style = {.color = 0xE81123}, .what = marks::Shape{.kind = marks::Shape::Kind::Box, .from = {at.left, at.top}, .to = {at.right, at.bottom}}};
}
// Somewhere, if it doesn't matter where.
marks::Mark mark(marks::MarkId id) { return box(id, {static_cast<int>(id) * 10, 10, static_cast<int>(id) * 10 + 5, 20}); }

// The numbers of the marks, and 0 for a blur.
std::vector<marks::MarkId> order(const Sheet& sheet) {
    std::vector<marks::MarkId> ids;
    for (const Piece& piece : sheet.pieces) {
        const auto* const each = std::get_if<marks::Mark>(&piece);
        ids.push_back(each ? each->id : 0);
    }
    return ids;
}
using Order = std::vector<marks::MarkId>;

void undoesEverything() {
    Drawing drawing(Picture);
    CHECK(!drawing.canUndo() && !drawing.canRedo() && !drawing.isChanged());
    drawing.undo();
    drawing.redo();
    CHECK(drawing.newId() == 1 && drawing.newId() == 2);
    drawing.put({mark(1)});
    drawing.put({mark(2), mark(3)});
    drawing.remove(std::array{marks::MarkId{1}});
    drawing.cropTo({10, 10, 100, 100});
    drawing.eraseAll();
    CHECK((drawing.now() == Sheet{.pieces = {}, .crop = {10, 10, 100, 100}}));
    drawing.undo();
    drawing.undo();
    CHECK((drawing.now() == Sheet{.pieces = {mark(2), mark(3)}, .crop = Picture}));
    drawing.undo();
    CHECK((order(drawing.now()) == Order{1, 2, 3}) && marksOn(drawing.now()).size() == 3);
    drawing.redo();
    CHECK(drawing.canRedo());
    drawing.put({mark(4)});  // another way from here on
    CHECK(!drawing.canRedo() && (order(drawing.now()) == Order{2, 3, 4}) && drawing.newId() == 3);
    while (drawing.canUndo()) {
        drawing.undo();
    }
    CHECK((drawing.now() == Sheet{.pieces = {}, .crop = Picture}) && !drawing.isChanged());
}

void changesMarks() {
    Drawing drawing(Picture);
    drawing.put({mark(1), mark(2), mark(3)});
    drawing.put({moved(mark(2), 100, 0)});  // stays in its place among the others
    CHECK((order(drawing.now()) == Order{1, 2, 3}) && std::get<marks::Mark>(drawing.now().pieces[1]) == moved(mark(2), 100, 0));
    drawing.blur({0, 0, 50, 50}, 7);
    drawing.bringToFront(std::array{marks::MarkId{1}, marks::MarkId{2}});
    CHECK((order(drawing.now()) == Order{3, 0, 1, 2}));
    drawing.sendToBack(std::array{marks::MarkId{2}});
    CHECK((order(drawing.now()) == Order{2, 3, 0, 1}));
    drawing.undo();
    drawing.undo();
    CHECK((order(drawing.now()) == Order{1, 2, 3, 0}));
}

void takesARowAsOneStep() {
    using enum Drawing::Series;
    Drawing drawing(Picture);
    drawing.put({mark(1), mark(2)});
    for (int i = 1; i <= 5; ++i) {
        drawing.put({moved(mark(1), i, 0)}, Nudge);
    }
    drawing.put({moved(mark(2), 1, 0)}, Nudge);  // another one
    drawing.put({moved(mark(2), 2, 0)}, Look);   // something else
    drawing.undo();
    drawing.undo();
    CHECK((drawing.now().pieces == std::vector<Piece>{moved(mark(1), 5, 0), mark(2)}));
    drawing.undo();
    CHECK((drawing.now().pieces == std::vector<Piece>{mark(1), mark(2)}));
    drawing.put({moved(mark(1), 1, 0)}, Nudge);
    drawing.put({mark(1)}, Nudge);  // and back again, which is nothing at all
    drawing.put({moved(mark(1), 0, 1)}, Nudge);
    drawing.saved(drawing.now());
    drawing.put({moved(mark(1), 0, 2)}, Nudge);
    CHECK(drawing.isChanged());
    drawing.undo();
    CHECK(!drawing.isChanged());
    drawing.undo();
    CHECK((drawing.now().pieces == std::vector<Piece>{mark(1), mark(2)}));
    drawing.undo();
    CHECK(drawing.now().pieces.empty());
}

void blurs() {
    Drawing drawing(Picture);
    drawing.blur({-10, 20, 50, 60}, 7);
    const Blur first{.area = {0, 20, 50, 60}, .chance = 7};
    CHECK(drawing.now().pieces == std::vector<Piece>{first});
    drawing.blur({500, 500, 600, 600}, 8);  // not on the picture
    CHECK(drawing.now().pieces.size() == 1);
    drawing.put({mark(1)});
    drawing.remove(first);  // whatever came after it stays
    CHECK((order(drawing.now()) == Order{1}));
    drawing.remove(first);  // it is gone already
    drawing.undo();
    drawing.eraseAll();
    CHECK(drawing.now().pieces == std::vector<Piece>{first});  // what is hidden stays hidden
    drawing.undo();
    CHECK(drawing.now().pieces.size() == 2);
}

void knowsWhatShows() {
    // One under a blur and out of it on the right, one above it, and one beside it.
    const Sheet sheet{.pieces = {box(1, {10, 10, 80, 30}), Blur{.area = {0, 0, 40, 40}}, box(2, {5, 5, 20, 20}), box(3, {100, 10, 120, 30}), Blur{.area = {200, 0, 220, 20}}},
                      .crop = Picture};
    CHECK(pieceAt(sheet, 5, 12, 2) == 2 && pieceAt(sheet, 30, 10, 2) == 1 && pieceAt(sheet, 80, 20, 2) == 0 && pieceAt(sheet, 210, 10, 2) == 4);
    CHECK(!pieceAt(sheet, 110, 20, 2) && pieceAt(sheet, 40, 20, 2) == std::nullopt);
    CHECK(isHidden(sheet, 1, 30, 10) && !isHidden(sheet, 1, 80, 20) && !isHidden(sheet, 2, 5, 12) && !isHidden(sheet, 9, 5, 12));
    CHECK(blurAt(sheet, 10, 10)->area.right == 40 && blurAt(sheet, 210, 10)->area.left == 200 && !blurAt(sheet, 50, 10));  // the first has a mark on it there
    CHECK(isBlurred(sheet.pieces, 1) && !isBlurred(sheet.pieces, 2) && !isBlurred(sheet.pieces, 3) && !isBlurred(sheet.pieces, 9));
    CHECK((blurredPlaces(sheet.pieces) == std::vector<Rect>{{0, 0, 40, 40}, {200, 0, 220, 20}}));
}

void takesNoStepForNothing() {
    Drawing drawing(Picture);
    drawing.eraseAll();
    drawing.remove(std::array{marks::MarkId{7}});
    drawing.put({});
    drawing.bringToFront({});
    drawing.cropTo(Picture);
    drawing.cropTo({500, 500, 600, 600});  // not in the picture
    CHECK(!drawing.canUndo());
    drawing.cropTo({-50, 100, 5000, 200});
    CHECK((drawing.now().crop == Rect{0, 100, 400, 200}));
}

void knowsWhatIsSaved() {
    Drawing drawing(Picture);
    drawing.put({mark(1)});
    const Sheet first = drawing.now();
    drawing.put({mark(2)});
    drawing.saved(first);  // the answer came after the next stroke
    CHECK(drawing.isChanged());
    drawing.undo();
    CHECK(!drawing.isChanged());
    drawing.undo();
    CHECK(drawing.isChanged());  // it was saved with a mark that isn't there any more
}

void dragsTheCropFrame() {
    using enum CropGrip;
    constexpr Rect frame{100, 100, 200, 180};
    CHECK((draggedCrop(frame, Whole, 1000, -1000, Picture) == Rect{300, 0, 400, 80}));
    CHECK((draggedCrop(frame, TopLeft, -30, 20, Picture) == Rect{70, 120, 200, 180}));
    CHECK((draggedCrop(frame, Right, 500, 500, Picture) == Rect{100, 100, 400, 180}));
    CHECK((draggedCrop(frame, Left, 500, 0, Picture) == Rect{192, 100, 200, 180}));
    CHECK((draggedCrop(frame, BottomRight, -500, -500, Picture) == Rect{100, 100, 108, 108}));
    CHECK((draggedCrop({0, 0, 3, 3}, Right, -2, 0, {0, 0, 3, 3}) == Rect{0, 0, 3, 3}));  // a tiny snip

    CHECK(gripAt(frame, {150, 140}, 8) == Whole && !gripAt(frame, {80, 140}, 8));
    CHECK(gripAt(frame, {95, 140}, 8) == Left && gripAt(frame, {205, 140}, 8) == Right);
    CHECK(gripAt(frame, {150, 93}, 8) == Top && gripAt(frame, {150, 187}, 8) == Bottom);
    CHECK(gripAt(frame, {93, 93}, 8) == TopLeft && gripAt(frame, {207, 187}, 8) == BottomRight);
    CHECK(gripAt(frame, {207, 93}, 8) == TopRight && gripAt(frame, {93, 187}, 8) == BottomLeft);
    CHECK(gripAt({100, 100, 110, 110}, {109, 109}, 8) == BottomRight);  // the nearer one
    CHECK(gripAt({100, 100, 110, 110}, {105, 105}, 8) == Whole);        // it can still be moved
}

void startsWithChanges() {
    // The snip was drawn on before and only copied, so its file doesn't have that yet.
    Drawing drawing(Picture, true);
    CHECK(drawing.isChanged() && !drawing.canUndo());
    drawing.put({mark(1)});
    drawing.undo();
    CHECK(drawing.isChanged());
    drawing.saved(drawing.now());
    CHECK(!drawing.isChanged());
}

}  // namespace

int main() {
    undoesEverything();
    changesMarks();
    takesARowAsOneStep();
    blurs();
    knowsWhatShows();
    takesNoStepForNothing();
    knowsWhatIsSaved();
    startsWithChanges();
    dragsTheCropFrame();
    return snip::test::checkResult();
}
