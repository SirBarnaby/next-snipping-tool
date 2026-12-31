// What a person does with marks, with a picture that has no history.

#include "Check.h"
#include "marks/MarkHand.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

using namespace snip;
using namespace snip::marks;

namespace {

constexpr Rect Picture{0, 0, 400, 300};
constexpr double Reach = 6;

struct Page {
    Page()
        : hand({.picture = [] { return Picture; },
                .marks = [this] { return marks; },
                         .put =
                             [this](const Marks& given, bool isNudge) {
                                 ++steps;
                                 nudges += isNudge ? 1 : 0;
                                 for (const Mark& mark : given) {
                                     const auto known = std::ranges::find(marks, mark.id, &Mark::id);
                                     known == marks.end() ? marks.push_back(mark) : static_cast<void>(*known = mark);
                                 }
                             },
                         .remove =
                             [this](const std::vector<MarkId>& ids) {
                                 ++steps;
                                 std::erase_if(marks, [&](const Mark& each) { return std::ranges::find(ids, each.id) != ids.end(); });
                             },
                         .newId = [this] { return ++lastId; },
                         .measured =
                             [](Mark mark) {
                                 if (auto* const words = std::get_if<Words>(&mark.what)) {
                                     words->taken = {static_cast<int>(words->text.size()) * mark.style.width / 2, mark.style.width * 4 / 3};
                                 }
                                 return mark;
                             }}) {}

    void press(float x, float y, bool extends = false) { hand.press({.x = x, .y = y}, 1, Reach, extends); }
    void move(float x, float y, bool isEven = false) { hand.move({.x = x, .y = y}, isEven); }
    void drag(float x, float y, float toX, float toY, bool isEven = false) {
        press(x, y);
        move((x + toX) / 2, (y + toY) / 2, isEven);
        move(toX, toY, isEven);
        hand.release(true);
    }
    void click(float x, float y, bool extends = false) {
        press(x, y, extends);
        hand.release(true);
    }
    [[nodiscard]] Rect frame(std::size_t i) const { return frameOf(marks.at(i)); }

    Marks marks;
    int steps = 0;
    int nudges = 0;
    MarkId lastId = 0;
    MarkHand hand;
};

bool has(const Page& page, const std::vector<MarkId>& ids) { return page.hand.chosen() == ids; }

void makesShapes() {
    Page page;
    page.hand.use(Tool::Box);
    page.drag(10, 10, 110, 60);
    CHECK(page.marks.size() == 1 && (page.frame(0) == Rect{10, 10, 110, 60}) && has(page, {1}) && page.hand.held().empty() && !page.hand.isBusy());
    // What was just made can be put right with the same tool.
    page.drag(110, 60, 120, 80);
    CHECK(page.marks.size() == 1 && (page.frame(0) == Rect{10, 10, 120, 80}));
    page.drag(65, 10, 70, 30);
    CHECK((page.frame(0) == Rect{10, 30, 120, 80}));  // by the handle in the middle
    page.drag(40, 80, 50, 90);
    CHECK((page.frame(0) == Rect{20, 40, 130, 90}));  // and by its line
    // Inside it there is room for another one.
    page.drag(45, 55, 60, 80, true);
    CHECK(page.marks.size() == 2 && (page.frame(1) == Rect{45, 55, 70, 80}) && has(page, {2}) && page.steps == 5);

    page.press(200, 200);
    page.move(250, 250);
    CHECK(page.hand.isBusy() && page.hand.held().size() == 1 && page.hand.held()[0].id == 0 && page.marks.size() == 2);
    page.hand.release(false);
    CHECK(page.marks.size() == 2 && page.steps == 5 && page.hand.held().empty());
    page.click(300, 200);
    CHECK(page.marks.size() == 2 && has(page, {}));
    page.click(20, 80);  // a click on something takes it, whatever the tool
    CHECK(has(page, {1}));

    page.hand.use(Tool::Arrow);
    CHECK(has(page, {}));
    page.drag(200, 100, 300, 105, true);
    CHECK(toolOf(page.marks.back()) == Tool::Arrow && (page.frame(2) == Rect{200, 100, 300, 100}));
}

void drawsByHand() {
    Page page;
    page.hand.use(Tool::Pen);
    page.drag(10, 10, 50, 10);
    page.drag(50, 10, 50, 50);  // right where the last one ends
    CHECK(page.marks.size() == 2 && has(page, {}) && std::get<Ink>(page.marks[1].what).spots->size() == 3);
    page.click(100, 100);
    CHECK(page.marks.size() == 3 && std::get<Ink>(page.marks[2].what).spots->size() == 1);  // a dot
    page.hand.use(Tool::Highlighter);
    page.drag(10, 100, 200, 110, true);
    const auto& ink = std::get<Ink>(page.marks[3].what);
    CHECK(ink.pen.kind == Pen::Kind::Highlighter && ink.pen.height == 24 && ink.spots->size() == 2 && (page.frame(3) == Rect{10, 100, 200, 100}));
    CHECK(toolOf(page.marks[3]) == Tool::Highlighter && toolOf(page.marks[0]) == Tool::Pen);
}

void counts() {
    Page page;
    page.hand.use(Tool::Step);
    page.click(50, 50);
    page.click(150, 50);
    page.drag(250, 50, 260, 90);  // it follows until the button is let go
    CHECK(page.marks.size() == 3 && std::get<Step>(page.marks[2].what).number == 3 && (std::get<Step>(page.marks[2].what).at == Point{260, 90}));
    page.marks.erase(page.marks.begin());
    page.click(50, 200);
    CHECK(std::get<Step>(page.marks.back().what).number == 4);
}

void choosesAndMoves() {
    Page page;
    page.hand.use(Tool::Box);
    page.drag(10, 10, 60, 60);
    page.drag(100, 100, 160, 160);
    page.hand.use(Tool::Choose);
    page.click(10, 30);
    CHECK(has(page, {1}));
    page.click(100, 130, true);
    CHECK(has(page, {1, 2}));
    page.drag(10, 30, 30, 35);  // both
    CHECK((page.frame(0) == Rect{30, 15, 80, 65}) && (page.frame(1) == Rect{120, 105, 180, 165}) && page.steps == 3);
    page.click(120, 130, true);
    CHECK(has(page, {1}));
    page.press(30, 30, true);  // held down for both, so it still can be dragged
    page.move(30, 60);
    page.hand.release(false);
    CHECK(has(page, {1}));
    page.press(30, 30);
    page.move(32, 31);  // no more than a click that trembles
    CHECK(page.hand.held().empty());
    page.hand.release(true);
    CHECK(page.steps == 3);
    page.drag(30, 30, -900, 30);
    CHECK(page.frame(0).right == 12);  // some of it stays in the picture
    page.click(300, 250);
    CHECK(has(page, {}));

    CHECK(page.hand.gripAt(120, 130, Reach) == Grip::Whole && !page.hand.gripAt(300, 250, Reach));
    page.hand.choose({2});
    CHECK(page.hand.gripAt(180, 165, Reach) == Grip::BottomRight);
    page.hand.nudge(1, 0);
    page.hand.nudge(0, -10);
    CHECK((page.frame(1) == Rect{121, 95, 181, 155}) && page.nudges == 2);
    page.hand.add(page.hand.chosenMarks());
    CHECK(page.marks.size() == 3 && has(page, {3}) && (page.frame(2) == Rect{133, 107, 193, 167}));
    page.hand.removeChosen();
    CHECK(page.marks.size() == 2 && has(page, {}));
    const Marks copied{moved(page.marks[1], 50, 50)};
    page.hand.add(copied);
    page.hand.add(copied);
    CHECK((page.frame(2) == page.frame(1).moved(50, 50)) && (page.frame(3) == page.frame(1).moved(62, 62)) && has(page, {5}));
    page.hand.removeChosen();
    page.hand.choose({4});
    page.hand.removeChosen();

    Mark pen{.style = {.color = 1, .width = 4}, .what = Ink{.pen = {.width = 4, .height = 4, .isSmooth = false}}};
    pen = restyled(pen, {.color = 2, .opacity = 50, .width = 9});
    CHECK(std::get<Ink>(pen.what).pen.height == 9 && !std::get<Ink>(pen.what).pen.isSmooth && pen.style.color == 2);

    const int before = page.steps;
    page.hand.removeChosen();
    page.hand.add({});
    page.hand.nudge(1, 1);
    CHECK(page.steps == before);

    CHECK(page.hand.chooseNext(true) && has(page, {1}) && page.hand.chooseNext(true) && has(page, {2}) && !page.hand.chooseNext(true) && has(page, {}));
    CHECK(page.hand.chooseNext(false) && has(page, {2}));
    page.marks.clear();  // undone
    CHECK(has(page, {}) && !page.hand.chooseNext(true));
}

void writes() {
    Page page;
    page.hand.use(Tool::Words);
    page.click(100, 100);
    CHECK(page.hand.writing() && page.hand.writing()->id == 0 && !page.hand.isChanged(L" \r ") && page.hand.isChanged(L"a"));
    page.hand.endWriting(L"Click here\r");
    CHECK(page.marks.size() == 1 && !page.hand.writing() && has(page, {1}) && page.steps == 1);
    const auto& words = std::get<Words>(page.marks[0].what);
    CHECK(words.text == L"Click here" && words.at.x == 100 && words.at.y == 84 && words.room == 300 && words.taken.width == 120);
    page.click(300, 250);
    page.hand.endWriting(L"  ");  // nothing was written
    CHECK(page.marks.size() == 1 && page.steps == 1);

    page.click(110, 100);  // on what is there
    CHECK(page.hand.writing() && page.hand.writing()->id == 1 && !page.hand.isChanged(L"Click here"));
    page.hand.restyleWriting({.color = 5, .width = 40});
    CHECK(page.hand.isChanged(L"Click here"));
    page.hand.endWriting(L"Click here");
    CHECK(page.marks[0].style.width == 40 && std::get<Words>(page.marks[0].what).taken.width == 200 && page.steps == 2);
    page.hand.use(Tool::Choose);
    CHECK(!page.hand.write(300, 250, Reach) && page.hand.write(110, 100, Reach));
    page.hand.endWriting(L"Click here");
    CHECK(page.hand.writeInChosen());
    page.hand.endWriting(L"");
    CHECK(!page.hand.writeInChosen() && page.marks.empty() && page.steps == 3);

    // A corner makes them larger, and what they take is measured anew.
    page.hand.use(Tool::Words);
    page.click(100, 100);
    page.hand.endWriting(L"abcd");
    page.drag(static_cast<float>(page.frame(0).right), static_cast<float>(page.frame(0).bottom), 200, 148);
    CHECK(page.marks[0].style.width == 48 && std::get<Words>(page.marks[0].what).taken.width == 96);

    // Words can be dragged with their own tool, also if they weren't chosen, and nothing else can.
    page.marks.push_back({.id = 90, .what = Shape{.kind = Shape::Kind::Line, .from = {10, 250}, .to = {200, 250}}});
    page.hand.letGo();
    const Rect before = page.frame(0);
    CHECK(page.hand.gripAt(before.left + 20, before.top + 20, Reach) == Grip::Whole && !page.hand.gripAt(100, 250, Reach));
    page.drag(static_cast<float>(before.left + 20), static_cast<float>(before.top + 20), static_cast<float>(before.left + 50), static_cast<float>(before.top + 60));
    CHECK(page.frame(0) == before.moved(30, 40) && !page.hand.writing() && has(page, {page.marks[0].id}));
}

void leavesWhatIsHidden() {
    Marks marks{{.id = 1, .what = Shape{.kind = Shape::Kind::Line, .from = {10, 50}, .to = {200, 50}}}};
    int steps = 0;
    MarkHand hand({.picture = [] { return Picture; },
                   .marks = [&] { return marks; },
                   .put = [&](const Marks&, bool) { ++steps; },
                   .remove = [&](const std::vector<MarkId>&) { ++steps; },
                   .newId = [] { return MarkId{2}; },
                   .measured = [](Mark mark) { return mark; },
                   .isHidden = [](MarkId, double x, double) { return x < 100; }});
    CHECK(!hand.gripAt(50, 50, Reach) && hand.gripAt(150, 50, Reach) == Grip::Whole);
    hand.press({.x = 50, .y = 50}, 1, Reach, false);
    hand.move({.x = 80, .y = 90}, false);
    hand.release(true);
    CHECK(hand.chosen().empty() && steps == 0);
    hand.press({.x = 150, .y = 50}, 1, Reach, false);
    hand.move({.x = 180, .y = 90}, false);
    hand.release(true);
    CHECK(hand.chosen() == std::vector<MarkId>{1} && steps == 1);
}

}  // namespace

int main() {
    makesShapes();
    drawsByHand();
    counts();
    choosesAndMoves();
    writes();
    leavesWhatIsHidden();
    return test::checkResult();
}
