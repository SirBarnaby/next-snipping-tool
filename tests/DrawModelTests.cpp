// What the window for drawing on a snip knows and does, without the window.

#include "Check.h"
#include "draw/DrawModel.h"

#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace snip;
using namespace snip::draw;
using Order = std::vector<MarkId>;

namespace {

constexpr double Reach = 6;

struct Page {
    explicit Page(bool isChanged = false)
        : model({.width = 400, .height = 300}, isChanged,
                {.measured =
                     [](marks::Mark mark) {
                         if (auto* const words = std::get_if<marks::Words>(&mark.what)) {
                             words->taken = {static_cast<int>(words->text.size()) * mark.style.width / 2, mark.style.width * 4 / 3};
                         }
                         return mark;
                     },
                 .chance = [this] { return ++chances; }}) {}

    void press(float x, float y) { model.pressMarks({.x = x, .y = y}, 1, Reach, false); }
    void move(float x, float y) { model.hand().move({.x = x, .y = y}, false); }
    void drag(float x, float y, float toX, float toY) {
        press(x, y);
        move((x + toX) / 2, (y + toY) / 2);
        move(toX, toY);
        model.hand().release(true);
    }
    void draw(Tool tool, float x, float y, float toX, float toY) {
        model.choose(tool);
        drag(x, y, toX, toY);
    }
    void rubOut(float x, float y) { model.rub(x, y, Reach, true); }
    void choose(Order ids) {
        model.choose(Tool::Select);
        model.hand().choose(std::move(ids));
    }
    [[nodiscard]] Order order() const { return marks::idsOf(model.sheet().marks); }
    [[nodiscard]] std::uint64_t chanceOf(std::size_t mark) const { return std::get<marks::Shape>(model.sheet().marks[mark].what).chance; }
    [[nodiscard]] int value(Setting setting) const { return model.value(setting).value_or(-999); }

    std::uint64_t chances = 0;
    DrawModel model;
};

void hasOneHistoryForEverything() {
    Page page;
    DrawModel& model = page.model;
    CHECK(!model.look(Command::Undo).isOn && !model.look(Command::Delete).isOn && !model.look(Command::ChooseAll).isOn);
    page.draw(Tool::Box, 10, 10, 60, 40);
    page.draw(Tool::Blur, 100, 100, 150, 130);
    model.run(Command::Rotate);
    model.set(Setting::Scale, 50);
    model.settle();
    model.set(Setting::BorderWidth, 4);
    CHECK((finishedSize(model.sheet()) == Extent{158, 208}) && model.drawing().isChanged());
    model.choose(Tool::Crop);
    model.dragCrop(model.cropFrame(), CropGrip::Left, 100, 0);
    CHECK(model.hasCropToApply() && model.look(Command::ApplyCrop).isOn && !model.look(Command::Redo).isOn);
    model.run(Command::Undo);  // only the frame, which nobody has applied
    CHECK(!model.hasCropToApply() && model.tool() == Tool::Crop && model.sheet().border.width == 4);
    model.dragCrop(model.cropFrame(), CropGrip::Left, 100, 0);
    model.choose(Tool::Pen);  // which means it
    CHECK(model.sheet().framing.crop.left == 100 && model.tool() == Tool::Pen);
    for (const Extent size : {Extent{158, 208}, Extent{150, 200}, Extent{300, 400}, Extent{400, 300}}) {
        model.run(Command::Undo);
        CHECK(finishedSize(model.sheet()) == size);
    }
    CHECK((page.order() == Order{1, 2}));
    model.run(Command::Undo);
    model.run(Command::Undo);
    CHECK(!model.look(Command::Undo).isOn && !model.drawing().isChanged());
    model.run(Command::Redo);
    CHECK((page.order() == Order{1}));
}

void changesWhatIsChosen() {
    Page page;
    DrawModel& model = page.model;
    page.draw(Tool::Box, 10, 10, 60, 40);
    CHECK((model.hand().chosen() == Order{1}) && model.shownTool() == Tool::Box);
    model.run(Command::Duplicate);
    CHECK((page.order() == Order{1, 2}) && (model.hand().chosen() == Order{2}));
    CHECK(page.value(Setting::MarkLeft) > 10 && page.value(Setting::MarkWidth) == 50 && page.value(Setting::MarkHeight) == 30);
    // Exactly there, also several times.
    model.set(Setting::MarkLeft, 100);
    model.nudge(Setting::MarkLeft, 1);
    model.set(Setting::MarkTop, 90);
    model.set(Setting::MarkWidth, 20);
    model.set(Setting::MarkHeight, 25);
    CHECK((frameOf(model.sheet().marks[1]) == Rect{101, 90, 121, 115}));
    model.run(Command::Undo);
    model.run(Command::Undo);
    model.run(Command::Undo);
    model.run(Command::Undo);
    CHECK(page.value(Setting::MarkLeft) < 100 && model.sheet().marks.size() == 2);  // both of the first setting were one step
    model.set(Setting::MarkLeft, 5000);
    CHECK(page.value(Setting::MarkLeft) == 399);  // some of it stays
    model.run(Command::ToBack);
    CHECK((page.order() == Order{2, 1}));
    model.run(Command::ToFront);
    CHECK((page.order() == Order{1, 2}));
    model.run(Command::ChooseAll);
    CHECK((model.hand().chosen() == Order{1, 2}) && model.tool() == Tool::Select && !model.isOn(Setting::MarkLeft) && model.isOn(Setting::Thickness));
    model.set(Setting::Color, 0x00FF00);
    CHECK(model.sheet().marks[0].style.color == 0x00FF00 && model.sheet().marks[1].style.color == 0x00FF00);
    model.run(Command::Delete);
    CHECK(model.sheet().marks.empty());
}

void countsFromTheCorner() {
    Page page;
    DrawModel& model = page.model;
    page.draw(Tool::Box, 110, 60, 160, 90);
    model.choose(Tool::Crop);
    CHECK(page.value(Setting::CropWidth) == 400 && model.isOn(Setting::CropLeft));
    model.set(Setting::CropWidth, 200);
    model.set(Setting::CropLeft, 100);
    model.set(Setting::CropTop, 5000);  // as far down as it can
    CHECK((model.cropFrame() == Area{100, 0, 300, 300}));
    model.set(Setting::CropHeight, 250);
    model.set(Setting::CropTop, 50);
    model.run(Command::ApplyCrop);
    CHECK((model.sheet().framing.crop == Area{100, 50, 300, 300}) && model.tool() == Tool::Select && !model.isOn(Setting::CropLeft));
    page.choose({1});
    CHECK(page.value(Setting::MarkLeft) == 10 && page.value(Setting::MarkTop) == 10);
    model.set(Setting::MarkLeft, 0);
    CHECK(frameOf(model.sheet().marks[0]).left == 100);
}

void knowsWhatHasASize() {
    Page page;
    DrawModel& model = page.model;
    page.draw(Tool::Step, 50, 50, 50, 50);
    CHECK(model.isOn(Setting::MarkLeft) && !model.isOn(Setting::MarkWidth) && !model.isOn(Setting::MarkHeight) && model.isOn(Setting::TextSize));
    page.draw(Tool::Line, 10, 10, 90, 10);
    CHECK(page.value(Setting::MarkHeight) == 0 && page.value(Setting::MarkWidth) == 80);
    model.set(Setting::MarkHeight, 30);
    CHECK((frameOf(model.sheet().marks[1]) == Rect{10, 10, 90, 40}));
    page.draw(Tool::Words, 200, 100, 200, 100);
    model.hand().endWriting(L"Two words");
    page.choose({3});
    CHECK(model.isOn(Setting::MarkWidth) && !model.isOn(Setting::MarkHeight));
    model.choose(Tool::Blur);
    CHECK(!model.isOn(Setting::Color) && !model.isOn(Setting::Opacity) && !model.isOn(Setting::MarkLeft));
    model.choose(Tool::Dim);
    CHECK(!model.isOn(Setting::Color) && page.value(Setting::Opacity) == 50);
}

void setsTheSizeOfTheResult() {
    Page page;
    DrawModel& model = page.model;
    CHECK(page.value(Setting::Width) == 400 && page.value(Setting::Scale) == 100 && page.value(Setting::BorderWidth) == 0);
    CHECK(!model.isOn(Setting::BorderColor));
    model.set(Setting::BorderWidth, 10);
    model.set(Setting::BorderColor, 0x123456);
    model.set(Setting::Width, 220);  // with the border
    CHECK((finishedSize(model.sheet()) == Extent{220, 170}) && page.value(Setting::Scale) == 50 && page.value(Setting::BorderColor) == 0x123456);
    model.set(Setting::Height, 320);  // and both together
    CHECK((finishedSize(model.sheet()) == Extent{420, 320}));
}

void picksColors() {
    Page page;
    DrawModel& model = page.model;
    const auto pick = [&](std::uint32_t color) {
        model.choose(Tool::PickColor);
        CHECK(model.isOn(Setting::Color));
        model.pickColor(color);
    };
    page.draw(Tool::Arrow, 10, 10, 60, 40);
    model.choose(Tool::Box);
    pick(0x111111);
    CHECK(model.tool() == Tool::Box && page.value(Setting::Color) == 0x111111 && model.sheet().marks[0].style.color != 0x111111);
    page.choose({1});
    pick(0x222222);
    CHECK(model.tool() == Tool::Select && (model.hand().chosen() == Order{1}) && model.sheet().marks[0].style.color == 0x222222);
    model.hand().letGo();
    model.choose(Tool::Hand);
    pick(0x333333);  // nothing is meant, so it is for what drew last
    CHECK(model.tool() == Tool::Box && page.value(Setting::Color) == 0x333333);
    model.choose(Tool::Blur);
    pick(0x444444);
    CHECK(model.tool() == Tool::Box && page.value(Setting::Color) == 0x444444);
    model.choose(Tool::Select);
    model.choose(Tool::PickColor);
    model.set(Setting::Color, 0x555555);  // typed instead
    CHECK(page.value(Setting::Color) == 0x555555 && model.tool() == Tool::PickColor);
    model.choose(Tool::Box);
    CHECK(page.value(Setting::Color) == 0x555555);
}

void keepsTheRulerBesideThePens() {
    Page page;
    DrawModel& model = page.model;
    model.choose(Tool::Ruler);
    CHECK(model.tool() == Tool::Pen && model.hasRuler() && model.look(Tool::Ruler).isChecked && model.look(Tool::Pen).isChecked);
    model.choose(Tool::Highlighter);
    CHECK(model.hasRuler());
    model.choose(Tool::Eraser);
    CHECK(!model.hasRuler() && !model.look(Tool::Ruler).isChecked);
    model.choose(Tool::Pen);
    CHECK(model.hasRuler());
    model.choose(Tool::Ruler);
    CHECK(!model.hasRuler() && model.tool() == Tool::Pen);
}

void showsBlursWhileTheyAreDragged() {
    Page page;
    DrawModel& model = page.model;
    page.draw(Tool::Box, 110, 110, 140, 120);
    model.choose(Tool::Blur);
    page.press(100, 100);
    page.move(150, 130);
    CHECK(model.painted().size() == 2 && marks::isBlur(model.painted()[1]));
    const std::uint64_t chance = std::get<marks::Shape>(model.painted()[1].what).chance;
    model.hand().release(true);
    CHECK(page.chanceOf(1) == chance && chance != 0);  // so its pattern stays what it was
    page.press(120, 115);
    page.move(220, 115);
    CHECK(model.painted().size() == 2 && frameOf(model.painted()[1]).left == 200);
    model.hand().release(true);
    CHECK(page.chanceOf(1) == chance);
    page.draw(Tool::Blur, 10, 200, 30, 230);
    CHECK(page.chanceOf(2) != chance);
    // Everything else shows by itself while it is dragged.
    model.choose(Tool::Select);
    page.press(110, 115);
    page.move(130, 115);
    CHECK((marks::idsOf(model.painted()) == Order{2, 3}));
    model.run(Command::Undo);  // which ends that first
    CHECK(!model.hand().isBusy() && model.painted().size() == 2);
}

void erases() {
    Page page;
    DrawModel& model = page.model;
    page.draw(Tool::Line, 10, 10, 90, 10);
    page.draw(Tool::Line, 10, 50, 90, 50);
    page.draw(Tool::Line, 110, 110, 190, 110);
    page.draw(Tool::Blur, 100, 100, 200, 120);
    page.draw(Tool::Dim, 10, 200, 60, 240);
    model.choose(Tool::Eraser);
    CHECK(!model.isMarking() && model.hand().chosen().empty());
    page.rubOut(20, 10);
    model.rub(20, 90, Reach, false);  // over the second line on the way
    CHECK(model.sheet().marks.size() == 3);
    model.rub(150, 110, Reach, false);  // rubbing over a blur isn't enough, and what lies under it can't be meant
    model.rub(10, 220, Reach, false);
    CHECK(model.sheet().marks.size() == 3);
    model.run(Command::Undo);  // all of that was one
    CHECK(model.sheet().marks.size() == 5);
    page.rubOut(150, 110);
    model.rub(110, 110, Reach, false);  // what was hidden there is only seen now
    page.rubOut(10, 220);
    CHECK((page.order() == Order{1, 2, 3}));
    model.rub(20, 10, Reach, false);
    CHECK(page.order().size() == 3);
    page.rubOut(110, 110);
    CHECK((page.order() == Order{1, 2}));
    model.run(Command::Undo);
    model.run(Command::Undo);
    model.run(Command::Undo);
    CHECK(model.sheet().marks.size() == 5);
    for (const auto& [x, y] : {std::pair{150, 110}, std::pair{10, 220}}) {  // as in Easy mode, which can't make another blur
        model.rub(x, y, Reach, true, DrawModel::Rubs::AllButBlurs);
    }
    CHECK((page.order() == Order{1, 2, 3, 4}));
}

void usesTheLookOfAMark() {
    Page page;
    DrawModel& model = page.model;
    page.draw(Tool::Arrow, 10, 10, 60, 40);
    model.set(Setting::Thickness, 9);
    model.choose(Tool::Arrow);
    model.choose(Tool::Pen);
    model.choose(Tool::Arrow);
    model.hand().letGo();
    model.set(Setting::Thickness, 3);
    page.choose({1});
    CHECK(model.look(Command::UseLook).words == L"Use this look for new arrows" && page.value(Setting::Thickness) == 9);
    model.run(Command::UseLook);
    model.choose(Tool::Arrow);
    CHECK(page.value(Setting::Thickness) == 9);
    page.draw(Tool::Blur, 100, 100, 150, 130);
    CHECK(!model.look(Command::UseLook).isOn);
}

void takesLinesOfThePens() {
    Page page;
    DrawModel& model = page.model;
    model.choose(Tool::Pen);
    marks::Mark line{.style = {.color = 0x0000FF, .width = 6}, .what = marks::inkOf({{.x = 10, .y = 10}, {.x = 50, .y = 60}}, {})};
    model.addLines({line, line});
    CHECK((page.order() == Order{1, 2}) && model.hand().chosen().empty());
    page.choose({2});
    CHECK(model.shownTool() == Tool::Pen && page.value(Setting::Thickness) == 6 && page.value(Setting::Color) == 0x0000FF);
    model.run(Command::Undo);
    CHECK(model.sheet().marks.empty() && !model.look(Command::Delete).isOn);

    // Nobody could see one beside the picture, or choose it again.
    marks::Mark beside = line;
    beside.what = marks::inkOf({{.x = -60, .y = -60}, {.x = -20, .y = -30}}, {});
    model.addLines({beside});
    CHECK(model.sheet().marks.empty() && !model.look(Command::Undo).isOn);
    model.addLines({beside, line});
    CHECK(model.sheet().marks.size() == 1);
}

void addsAnotherPicture() {
    Page page;
    DrawModel& model = page.model;
    model.choose(Tool::Pen);
    model.addPicture(Image(100, 40));
    CHECK(model.tool() == Tool::Select && (page.order() == Order{1}) && (model.hand().chosen() == Order{1}));
    CHECK(model.isOn(Setting::Opacity) && !model.isOn(Setting::Color) && !model.isOn(Setting::Thickness) && !model.look(Command::UseLook).isOn);
    CHECK(page.value(Setting::MarkWidth) == 100 && page.value(Setting::MarkHeight) == 40);
    model.set(Setting::MarkWidth, 200);
    CHECK(page.value(Setting::MarkHeight) == 80);
    model.set(Setting::Opacity, 30);
    CHECK(model.sheet().marks[0].style.opacity == 30);
    model.run(Command::Duplicate);
    CHECK(page.order().size() == 2);
    model.run(Command::Rotate);
    CHECK(std::get<marks::Photo>(model.sheet().marks[1].what).turns == 1 && model.sheet().turns == 1);
    page.rubOut(150, 200);
    CHECK(page.order().size() < 2);
    while (model.look(Command::Undo).isOn) {
        model.run(Command::Undo);
    }
    CHECK(page.order().empty());
}

void hasTheKeysOfTheOtherEditor() {
    CHECK(commandOf({.key = 'R', .ctrl = true}) == Command::Rotate && keyWords(Command::Save) == L"Ctrl+S" && keyWords(Command::ToFront).empty());
    CHECK(toolOf({.key = 'D'}) == Tool::Dim && toolOf({.key = 'U'}) == Tool::Ruler && !toolOf({.key = 'F'}) && !toolOf({.key = 'G'}));
}

}  // namespace

int main() {
    hasOneHistoryForEverything();
    changesWhatIsChosen();
    countsFromTheCorner();
    knowsWhatHasASize();
    setsTheSizeOfTheResult();
    picksColors();
    keepsTheRulerBesideThePens();
    showsBlursWhileTheyAreDragged();
    erases();
    usesTheLookOfAMark();
    takesLinesOfThePens();
    addsAnotherPicture();
    hasTheKeysOfTheOtherEditor();
    return snip::test::checkResult();
}
