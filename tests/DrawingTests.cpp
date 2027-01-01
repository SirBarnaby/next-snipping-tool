#include "Check.h"
#include "core/CropFrame.h"
#include "draw/Drawing.h"

#include <array>
#include <vector>

using namespace snip;
using namespace snip::draw;

namespace {

constexpr Rect Picture{0, 0, 400, 300};
constexpr Extent Size{.width = 400, .height = 300};

marks::Mark shape(MarkId id, const Rect& at, marks::Shape::Kind kind = marks::Shape::Kind::Box) {
    return {.id = id, .style = {.color = 0xE81123}, .what = marks::Shape{.kind = kind, .from = {at.left, at.top}, .to = {at.right, at.bottom}}};
}
// Somewhere, if it doesn't matter where.
marks::Mark mark(MarkId id) { return shape(id, {static_cast<int>(id) * 10, 10, static_cast<int>(id) * 10 + 5, 20}); }
marks::Mark blur(MarkId id, const Rect& at) { return shape(id, at, marks::Shape::Kind::Blur); }
marks::Mark dim(MarkId id, int opacity = 50) {
    marks::Mark made = shape(id, {static_cast<int>(id) * 10, 100, static_cast<int>(id) * 10 + 50, 150}, marks::Shape::Kind::Dim);
    made.style.opacity = opacity;
    return made;
}

using Order = std::vector<MarkId>;
Order order(const Sheet& sheet) { return marks::idsOf(sheet.marks); }
Sheet empty() { return {.framing = {.crop = {.right = 400, .bottom = 300}}}; }

void undoesEverything() {
    Drawing drawing(Size);
    CHECK(!drawing.canUndo() && !drawing.canRedo() && !drawing.isChanged() && drawing.now() == empty());
    drawing.undo();
    drawing.redo();
    CHECK(drawing.newId() == 1 && drawing.newId() == 2);
    drawing.put({mark(1)});
    drawing.put({mark(2), mark(3)});
    drawing.remove(std::array{MarkId{1}});
    drawing.cropTo({10, 10, 100, 100});
    drawing.eraseAll();
    CHECK(drawing.now().marks.empty() && (drawing.now().framing.crop == Area{10, 10, 100, 100}));
    drawing.undo();
    drawing.undo();
    CHECK((order(drawing.now()) == Order{2, 3}) && drawing.now().framing == empty().framing);
    drawing.undo();
    CHECK((order(drawing.now()) == Order{1, 2, 3}));
    drawing.redo();
    CHECK(drawing.canRedo());
    drawing.put({mark(4)});  // another way from here on
    CHECK(!drawing.canRedo() && (order(drawing.now()) == Order{2, 3, 4}) && drawing.newId() == 3);
    while (drawing.canUndo()) {
        drawing.undo();
    }
    CHECK(drawing.now() == empty() && !drawing.isChanged());
}

void changesMarks() {
    Sheet sheet = empty();
    put(sheet, {mark(1), mark(2), mark(3)});
    put(sheet, {moved(mark(2), 100, 0)});  // stays in its place among the others
    CHECK((order(sheet) == Order{1, 2, 3}) && sheet.marks[1] == moved(mark(2), 100, 0));
    put(sheet, {blur(4, {0, 0, 50, 50})});
    reorder(sheet, std::array{MarkId{1}, MarkId{2}}, true);
    CHECK((order(sheet) == Order{3, 4, 1, 2}));
    reorder(sheet, std::array{MarkId{2}}, false);
    CHECK((order(sheet) == Order{2, 3, 4, 1}));
    remove(sheet, std::array{MarkId{3}, MarkId{9}});
    CHECK((order(sheet) == Order{2, 4, 1}));
}

void dimsBehindEverything() {
    Sheet sheet = empty();
    put(sheet, {mark(1)});
    put(sheet, {dim(2, 40)});
    CHECK((order(sheet) == Order{2, 1}));
    put(sheet, {dim(3, 70)});  // all of it is as dark
    CHECK((order(sheet) == Order{2, 3, 1}) && sheet.marks[0].style.opacity == 70 && sheet.marks[2].style.opacity == 100);
    reorder(sheet, std::array{MarkId{3}}, true);
    reorder(sheet, std::array{MarkId{1}}, false);
    CHECK((order(sheet) == Order{2, 3, 1}));
}

void turns() {
    Drawing drawing(Size);
    drawing.put({mark(1)});
    drawing.cropTo({10, 20, 110, 70});
    drawing.change([](Sheet& sheet) { sheet.framing.scaleTo(200); });
    const Sheet before = drawing.now();
    drawing.rotate();
    CHECK((drawing.picture() == Extent{300, 400}) && drawing.now().turns == 1);
    CHECK((drawing.now().framing.crop == Area{230, 10, 280, 110}) && drawing.now().framing.width() == 100 && drawing.now().framing.height() == 200);
    CHECK((frameOf(drawing.now().marks[0]) == Rect{280, 10, 290, 15}));
    drawing.cropTo({0, 0, 5000, 5000});  // as large as it is turned
    CHECK((drawing.now().framing.crop == Area{0, 0, 300, 400}));
    drawing.undo();
    drawing.rotate();
    drawing.rotate();
    drawing.rotate();
    CHECK(drawing.now().turns == 0 && drawing.now().framing == before.framing && frameOf(drawing.now().marks[0]) == frameOf(mark(1)));
}

void knowsHowLargeItGets() {
    Sheet sheet = empty();
    CHECK((finishedSize(sheet) == Extent{400, 300}) && (turnedSize(Size, 3) == Extent{300, 400}) && turnedSize(Size, 2) == Size);
    sheet.framing.scaleTo(50);
    sheet.border = {.width = 3, .color = 0};
    CHECK((finishedSize(sheet) == Extent{206, 156}));
}

void takesARowAsOneStep() {
    const Drawing::Series one{.setting = editing::Setting::MarkPlace, .ids = {1}};
    const Drawing::Series other{.setting = editing::Setting::MarkPlace, .ids = {2}};
    const Drawing::Series look{.setting = editing::Setting::Color, .ids = {2}};
    Drawing drawing(Size);
    drawing.put({mark(1), mark(2)});
    for (int i = 1; i <= 5; ++i) {
        drawing.put({moved(mark(1), i, 0)}, one);
    }
    drawing.put({moved(mark(2), 1, 0)}, other);
    drawing.put({moved(mark(2), 2, 0)}, look);
    drawing.undo();
    drawing.undo();
    CHECK((drawing.now().marks == marks::Marks{moved(mark(1), 5, 0), mark(2)}));
    drawing.undo();
    CHECK((drawing.now().marks == marks::Marks{mark(1), mark(2)}));
    drawing.put({moved(mark(1), 1, 0)}, one);
    drawing.put({mark(1)}, one);  // and back again, which is nothing at all
    CHECK(!drawing.canRedo());
    drawing.put({moved(mark(1), 0, 1)}, one);
    drawing.saved(drawing.now());
    drawing.put({moved(mark(1), 0, 2)}, one);
    CHECK(drawing.isChanged());
    drawing.undo();
    CHECK(!drawing.isChanged());
    drawing.undo();
    CHECK((drawing.now().marks == marks::Marks{mark(1), mark(2)}));
    // Each time from how it was before, so nothing is lost on the way.
    const Drawing::Series scale{.setting = editing::Setting::Scale};
    for (const std::uint32_t percent : {5u, 77u, 100u, 50u}) {
        drawing.change([percent](Sheet& sheet) { sheet.framing.scaleTo(percent); }, scale);
    }
    CHECK(drawing.now().framing.width() == 200);
    drawing.settle();
    drawing.change([](Sheet& sheet) { sheet.framing.scaleTo(60); }, scale);
    drawing.undo();
    CHECK(drawing.now().framing.width() == 200);
    drawing.undo();
    drawing.undo();
    CHECK(drawing.now().marks.empty() && !drawing.canUndo());
}

void keepsBlursWhenAllIsErased() {
    Drawing drawing(Size);
    drawing.put({blur(1, {0, 20, 50, 60})});
    drawing.put({mark(2), dim(3)});
    drawing.eraseAll();
    CHECK((order(drawing.now()) == Order{1}));  // what is hidden stays hidden
    drawing.undo();
    CHECK(drawing.now().marks.size() == 3);
}

void knowsWhatLiesUnderABlur() {
    // One under a blur and out of it on the right, one above it, and one beside it.
    Sheet sheet = empty();
    put(sheet, {shape(1, {10, 10, 80, 30}), blur(2, {0, 0, 40, 40}), shape(3, {5, 5, 20, 20}), shape(4, {100, 10, 120, 30}), blur(5, {200, 0, 220, 20})});
    CHECK(isCovered(sheet, 1, 30, 10) && !isCovered(sheet, 1, 80, 20) && !isCovered(sheet, 3, 5, 12) && !isCovered(sheet, 9, 5, 12));
    CHECK((blurredPlaces(sheet.marks) == std::vector<Rect>{{0, 0, 40, 40}, {200, 0, 220, 20}}));
}

void takesNoStepForNothing() {
    Drawing drawing(Size);
    drawing.eraseAll();
    drawing.remove(std::array{MarkId{7}});
    drawing.put({});
    drawing.cropTo(Picture);
    drawing.cropTo({500, 500, 600, 600});  // not in the picture
    CHECK(!drawing.canUndo());
    drawing.cropTo({-50, 100, 5000, 200});
    CHECK((drawing.now().framing.crop == Area{0, 100, 400, 200}));
}

void knowsWhatIsSaved() {
    Drawing drawing(Size);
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
    Drawing drawing(Size, true);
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
    dimsBehindEverything();
    turns();
    knowsHowLargeItGets();
    takesARowAsOneStep();
    keepsBlursWhenAllIsErased();
    knowsWhatLiesUnderABlur();
    takesNoStepForNothing();
    knowsWhatIsSaved();
    startsWithChanges();
    dragsTheCropFrame();
    return snip::test::checkResult();
}
