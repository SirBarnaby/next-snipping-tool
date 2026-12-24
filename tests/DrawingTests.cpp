#include "Check.h"
#include "core/CropFrame.h"
#include "draw/Drawing.h"

#include <algorithm>
#include <array>
#include <variant>

using namespace snip;
using namespace snip::draw;

namespace {

constexpr Rect Picture{0, 0, 400, 300};

std::vector<StrokeNumber> strokesOf(const Sheet& sheet) {
    std::vector<StrokeNumber> strokes;
    for (const Mark& mark : sheet.marks) {
        if (const auto* const stroke = std::get_if<StrokeNumber>(&mark)) {
            strokes.push_back(*stroke);
        }
    }
    return strokes;
}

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
    CHECK((drawing.now() == Sheet{.marks = {}, .crop = {10, 10, 100, 100}}));
    drawing.undo();
    drawing.undo();
    CHECK((drawing.now() == Sheet{.marks = {2u, 3u}, .crop = Picture}));
    drawing.undo();
    CHECK((strokesOf(drawing.now()) == std::vector<StrokeNumber>{1, 2, 3}));
    drawing.redo();
    CHECK(drawing.canRedo());
    drawing.add(std::array{4u});  // another way from here on
    CHECK(!drawing.canRedo() && (strokesOf(drawing.now()) == std::vector<StrokeNumber>{2, 3, 4}));
    while (drawing.canUndo()) {
        drawing.undo();
    }
    CHECK((drawing.now() == Sheet{.marks = {}, .crop = Picture}) && !drawing.isChanged());
}

void blursAndWrites() {
    Drawing drawing(Picture);
    drawing.blur({-10, 20, 50, 60}, 7);
    const Blur first{.area = {0, 20, 50, 60}, .chance = 7};
    CHECK(drawing.now().marks == std::vector<Mark>{first});
    drawing.blur({500, 500, 600, 600}, 8);  // not on the picture
    drawing.write({.at = {5, 6}, .text = L"", .color = 0, .size = 20});
    CHECK(drawing.now().marks.size() == 1);
    const Words words{.at = {5, 6}, .text = L"Here", .color = 0xE81123, .size = 20};
    drawing.write(words);
    drawing.add(std::array{1u});
    drawing.rewrite(words, words);  // nothing has changed
    CHECK((drawing.now().marks == std::vector<Mark>{first, words, 1u}));
    Words moved = words;
    moved.at = {50, 60};
    drawing.rewrite(words, moved);
    CHECK((drawing.now().marks == std::vector<Mark>{first, 1u, moved}));  // on top, as what was done last
    drawing.rewrite(moved, {});
    drawing.remove(moved);  // it is gone already
    CHECK((drawing.now().marks == std::vector<Mark>{first, 1u}));
    drawing.remove(first);  // whatever came after it stays
    CHECK(drawing.now().marks == std::vector<Mark>{1u});
    drawing.undo();
    drawing.undo();
    drawing.eraseAll();
    CHECK(drawing.now().marks == std::vector<Mark>{first});  // what is hidden stays hidden
    drawing.undo();
    CHECK(drawing.now().marks.size() == 3);
}

void knowsWhatLiesUnderABlur() {
    const auto boundsOf = [](const Mark& mark) {
        const auto* const stroke = std::get_if<StrokeNumber>(&mark);
        const int at = stroke ? static_cast<int>(*stroke) : std::get<Words>(mark).at.x;
        return Rect{at, 0, at + 10, 10};
    };
    const Sheet sheet{.marks = {5u, 100u, Words{.at = {15, 0}, .text = L"a"}, Blur{.area = {0, 0, 20, 20}}, 6u, Blur{.area = {200, 0, 220, 20}}, 205u},
                      .crop = Picture};
    // What is under it, also in part. Not what is beside it, or was drawn later.
    const Layers layers = layersOf(sheet, boundsOf);
    CHECK((layers.ground == std::vector<std::size_t>{0, 2, 3, 5}) && (layers.strokes == std::vector<std::size_t>{1, 4, 6}) && layers.words.empty());
    // Of two that look the same, the upper one goes.
    CHECK((without({.marks = {5u, 6u, 5u}, .crop = Picture}, 5u).marks == std::vector<Mark>{5u, 6u}));
    CHECK((blurredPlaces(sheet) == std::vector<Rect>{{0, 0, 20, 20}, {200, 0, 220, 20}}) && (strokesOf(sheet) == std::vector<StrokeNumber>{5, 100, 6, 205}));
}

void drawsArrowsAndBoxes() {
    const auto arrow = arrowLine({10, 10}, {110, 10}, 4);
    CHECK(arrow.size() == 5 && arrow[0].x == 10 && arrow[1].x == 110 && arrow[3].x == 110);
    CHECK(arrow[2].x < 100 && arrow[2].x > 85 && arrow[2].y < 5 && arrow[4].y > 15);
    CHECK(arrowLine({10, 10}, {20, 10}, 4)[2].x > 13);  // a short one isn't all head
    CHECK(arrowLine({10, 10}, {10, 10}, 4).empty() && boxLine({10, 10}, {40, 10}).empty());
    const auto box = boxLine({40, 30}, {10, 10});
    CHECK(box.size() == 5 && box.front().x == box.back().x && box.front().y == box.back().y && box[2].x == 10 && box[2].y == 10);
    CHECK((evenArrow({0, 0}, {100, 8}) == Point{100, 0}) && (evenArrow({0, 0}, {90, 110}) == Point{100, 100}));
    CHECK((evenArrow({50, 50}, {48, -50}) == Point{50, -50}) && (evenBox({50, 50}, {20, 90}) == Point{10, 90}));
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
    blursAndWrites();
    drawsArrowsAndBoxes();
    knowsWhatLiesUnderABlur();
    takesNoStepForNothing();
    knowsWhatIsSaved();
    startsWithChanges();
    dragsTheCropFrame();
    return snip::test::checkResult();
}
