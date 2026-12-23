#include "Check.h"
#include "core/CropFrame.h"
#include "draw/Drawing.h"

#include <array>

using namespace snip;
using namespace snip::draw;

namespace {

constexpr Rect Picture{0, 0, 400, 300};

void undoesEverything() {
    Drawing drawing(Picture);
    CHECK(!drawing.canUndo() && !drawing.canRedo() && !drawing.isChanged());
    drawing.undo();
    drawing.redo();
    drawing.add(std::array{1u});
    drawing.add(std::array{2u, 3u});
    drawing.erase(std::array{1u});
    drawing.cropTo({10, 10, 100, 100});
    drawing.eraseAll();
    CHECK((drawing.now() == Sheet{.strokes = {}, .crop = {10, 10, 100, 100}}));
    drawing.undo();
    drawing.undo();
    CHECK((drawing.now() == Sheet{.strokes = {2, 3}, .crop = Picture}));
    drawing.undo();
    CHECK((drawing.now().strokes == std::vector<StrokeNumber>{1, 2, 3}));
    drawing.redo();
    CHECK(drawing.canRedo());
    drawing.add(std::array{4u});  // another way from here on
    CHECK(!drawing.canRedo() && (drawing.now().strokes == std::vector<StrokeNumber>{2, 3, 4}));
    while (drawing.canUndo()) {
        drawing.undo();
    }
    CHECK((drawing.now() == Sheet{.strokes = {}, .crop = Picture}) && !drawing.isChanged());
}

void takesNoStepForNothing() {
    Drawing drawing(Picture);
    drawing.eraseAll();
    drawing.erase(std::array{7u});
    drawing.add({});
    drawing.cropTo(Picture);
    drawing.cropTo({500, 500, 600, 600});  // not in the picture
    CHECK(!drawing.canUndo());
    drawing.cropTo({-50, 100, 5000, 200});
    CHECK((drawing.now().crop == Rect{0, 100, 400, 200}));
}

void knowsWhatIsSaved() {
    Drawing drawing(Picture);
    drawing.add(std::array{1u});
    const Sheet first = drawing.now();
    drawing.add(std::array{2u});
    drawing.saved(first);  // the answer came after the next stroke
    CHECK(drawing.isChanged());
    drawing.undo();
    CHECK(!drawing.isChanged());
    drawing.undo();
    CHECK(drawing.isChanged());  // it was saved with a stroke that isn't there any more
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
    drawing.add(std::array{1u});
    drawing.undo();
    CHECK(drawing.isChanged());
    drawing.saved(drawing.now());
    CHECK(!drawing.isChanged());
}

}  // namespace

int main() {
    undoesEverything();
    takesNoStepForNothing();
    knowsWhatIsSaved();
    startsWithChanges();
    dragsTheCropFrame();
    return snip::test::checkResult();
}
