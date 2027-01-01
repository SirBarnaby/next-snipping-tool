// Words, lines and shapes in the frame editor, with a painter that knows only boxes.

#include "Check.h"
#include "GifSamples.h"
#include "MarkSamples.h"
#include "recorder/FrameRenderer.h"
#include "recorder/editor/EditorModel.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::Point;
using snip::Rect;
using snip::marks::frameOf;
using snip::marks::Mark;
using snip::marks::MarkId;
using snip::test::colorAt;
using snip::test::plain;

namespace {

constexpr EditorModel::Time Now = 50s;
constexpr std::int32_t Red = 0xE81123;
constexpr std::int32_t Blue = 0x0078D7;

Clip recorded(std::uint32_t frames) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(120, 80);
    for (std::uint32_t i = 0; i < frames; ++i) {
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(120, 80, i + 1))), .pointer = {}, .delay = Hundredths{4}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = 120, .bottom = 80};
    return clip;
}

// All of its frame in its color, so a test can see where it is.
MarkPaint paint() {
    return {.measured =
                [](Mark mark) {
                    if (auto* const words = std::get_if<snip::marks::Words>(&mark.what)) {
                        words->taken = {static_cast<int>(words->text.size()) * 10, mark.style.width};
                    }
                    return mark;
                },
            .picture =
                [](const Mark& mark) {
                    const Rect frame = frameOf(mark);
                    const Rect place{frame.left, frame.top, std::max(frame.right, frame.left + 1), std::max(frame.bottom, frame.top + 1)};
                    return snip::test::markAt(mark.id, place, 0xFF000000 | mark.style.color).picture;
                }};
}

struct Editor {
    explicit Editor(std::uint32_t frames) : model(recorded(frames), std::nullopt, paint()) {}

    void drag(float x, float y, float toX, float toY) {
        model.pressMarks({.x = x, .y = y}, 1, 5, false);
        model.marks().hand().move({.x = toX, .y = toY}, false);
        model.marks().hand().release(true);
    }
    void click(float x, float y, bool extends = false) {
        model.pressMarks({.x = x, .y = y}, 1, 5, extends);
        model.marks().hand().release(true);
    }
    void run(Command command) { model.run(command, Now); }
    [[nodiscard]] Rgb color(std::size_t frame, std::uint32_t x, std::uint32_t y) const {
        const Clip& clip = model.clip();
        return colorAt(FrameRenderer(clip).render(clip.frames.at(frame)), x, y);
    }
    [[nodiscard]] std::vector<MarkId> chosen() const { return model.marks().hand().chosen(); }
    [[nodiscard]] bool isOn(Command command) const { return model.look(command).isOn; }
    [[nodiscard]] bool isChecked(Command command) const { return model.look(command).isChecked; }

    EditorModel model;
};

void hasNoToolsWithoutAPainter() {
    EditorModel model(recorded(2));
    CHECK(!model.look(Tool::Box).isOn && model.look(Tool::Select).isOn && !model.isMarking() && !model.look(Command::AddPicture).isOn);
    model.choose(Tool::Box);
    CHECK(model.tool() == Tool::Select);
}

void putsMarksWhereTheyAreMeant() {
    Editor editor(4);
    editor.model.choose(Tool::Box);
    CHECK(editor.model.isMarking() && editor.isOn(Command::OnlyChosen) && !editor.isChecked(Command::OnlyChosen));
    editor.drag(10, 10, 50, 40);  // one frame is chosen, so it is for all
    CHECK(editor.color(0, 20, 20) == Red && editor.color(3, 20, 20) == Red && editor.color(3, 60, 20) == 4 && editor.chosen().size() == 1);

    editor.model.choose(Tool::Ellipse);
    editor.model.select(1);
    editor.model.select(2, true);
    editor.drag(60, 10, 100, 40);  // several are only those
    CHECK(editor.color(0, 70, 20) == 1 && editor.color(1, 70, 20) == Red && editor.color(2, 70, 20) == Red && editor.color(3, 70, 20) == 4);
    editor.model.select(0);
    CHECK(editor.chosen().empty());  // it isn't there
    editor.model.select(2);
    CHECK(editor.chosen() == std::vector<MarkId>{2} && editor.isChecked(Command::ShowInChosen) == false);

    editor.run(Command::ShowInChosen);
    CHECK(editor.color(1, 70, 20) == 2 && editor.color(2, 70, 20) == Red && editor.isChecked(Command::ShowInChosen));
    editor.run(Command::ShowInAll);
    CHECK(editor.color(0, 70, 20) == Red && editor.isChecked(Command::ShowInAll) && !editor.isChecked(Command::ShowInChosen));

    editor.run(Command::Undo);
    editor.run(Command::Undo);
    editor.run(Command::Undo);
    CHECK(editor.color(1, 70, 20) == 2 && editor.model.clip().marks.size() == 1);
    editor.model.select(0);
    editor.drag(60, 10, 100, 40);
    CHECK(editor.model.clip().marks.back().mark.id == 3);  // or Redo elsewhere could mean another one
}

void putsAnotherPictureOnAllFrames() {
    Editor editor(3);
    editor.model.choose(Tool::Pen);
    CHECK(editor.isOn(Command::AddPicture));
    editor.model.addPicture(snip::Image(40, 20));
    CHECK(editor.model.tool() == Tool::Select && editor.chosen().size() == 1);
    const Mark& mark = editor.model.clip().marks.at(0).mark;
    CHECK((frameOf(mark) == Rect{40, 30, 80, 50}) && editor.model.clip().framesWith(mark.id).size() == 1);
    CHECK(editor.color(0, 60, 40) == editor.color(2, 60, 40) && editor.color(2, 10, 10) == 3);
    editor.run(Command::Undo);
    CHECK(editor.model.clip().marks.empty());
}

void changesTheirLook() {
    Editor editor(2);
    EditorModel& model = editor.model;
    CHECK(!model.isOn(Setting::Thickness) && model.isOn(Setting::Color) && model.value(Setting::Color) == 0);  // of Fill
    model.choose(Tool::Box);
    CHECK(model.isOn(Setting::Thickness) && model.isOn(Setting::Corner) && !model.isOn(Setting::TextSize) && model.value(Setting::Ground) == NoColor);
    model.set(Setting::Thickness, 7);
    editor.drag(10, 10, 30, 30);
    model.set(Setting::Color, Blue);
    const std::size_t marks = model.clip().marks.size();
    CHECK(marks == 1 && editor.color(1, 20, 20) == Blue && model.clip().marks[0].mark.style.width == 7);
    for (const std::int32_t opacity : {90, 60, 2}) {  // a slider
        model.set(Setting::Opacity, opacity);
    }
    CHECK(model.value(Setting::Opacity) == 5);
    model.settle();
    model.set(Setting::Ground, Red);
    model.set(Setting::Ground, NoColor);
    editor.run(Command::Undo);
    CHECK(model.value(Setting::Opacity) == 100 && model.value(Setting::Color) == Blue);
    editor.run(Command::Redo);

    model.choose(Tool::Pen);
    CHECK(model.value(Setting::Color) == Red && model.value(Setting::Thickness) == 4 && !model.isOn(Setting::Ground));
    editor.drag(50, 50, 70, 50);
    model.choose(Tool::Select);
    editor.click(60, 50);
    editor.click(10, 20, true);
    CHECK(editor.chosen().size() == 2 && !model.value(Setting::Color) && !model.value(Setting::Thickness) && !model.marks().shownTool());
    CHECK(model.value(Setting::Corner) == 0 && model.isOn(Setting::Corner));  // only one of them has any
    model.set(Setting::Color, 0x123456);
    CHECK(editor.color(0, 20, 20) == 0x123456 && editor.color(0, 60, 50) == 0x123456 && model.value(Setting::Color) == 0x123456);
    editor.click(60, 50);
    CHECK(model.marks().shownTool() == Tool::Pen);
    model.set(Setting::Thickness, 10);
    CHECK(std::get<snip::marks::Ink>(model.clip().marks[1].mark.what).pen.width == 10);
    model.choose(Tool::Pen);
    CHECK(model.value(Setting::Color) == 0x123456 && model.value(Setting::Thickness) == 10);  // and so the next one looks
}

void picksColors() {
    Editor editor(2);
    EditorModel& model = editor.model;
    model.choose(Tool::PickColor);
    CHECK(!model.pickColor(5) && model.tool() == Tool::PickColor && model.value(Setting::Color) == 5);
    model.choose(Tool::Fill);
    model.choose(Tool::PickColor);
    CHECK(model.pickColor(6) && model.tool() == Tool::Fill && model.value(Setting::Color) == 6);
    model.choose(Tool::Arrow);
    model.choose(Tool::PickColor);
    CHECK(model.pickColor(7) && model.tool() == Tool::Arrow && model.value(Setting::Color) == 7);
    editor.drag(10, 10, 60, 10);
    model.choose(Tool::PickColor);
    CHECK(editor.chosen().size() == 1 && model.pickColor(8) && editor.chosen().size() == 1 && editor.color(0, 30, 10) == 8);
    model.choose(Tool::Select);
    model.choose(Tool::PickColor);
    CHECK(model.pickColor(9) && model.tool() == Tool::Select && editor.color(1, 30, 10) == 9);
    model.choose(Tool::Blur);
    CHECK(editor.chosen().empty());
}

void copiesMarksOrFrames() {
    Editor editor(3);
    EditorModel& model = editor.model;
    model.choose(Tool::Box);
    CHECK(model.meant(Command::Delete) == Command::Delete);
    model.run(Command::OnlyChosen, Now);
    editor.drag(10, 10, 30, 30);
    CHECK(model.meant(Command::Copy) == Command::Copy && model.meant(Command::Cut) == Command::CutMarks);  // the GIF, with what was just drawn
    model.choose(Tool::Select);
    CHECK(model.meant(Command::Copy) == Command::CopyMarks && model.meant(Command::Save) == Command::Save && !editor.isOn(Command::PasteMarks));
    editor.run(Command::CopyMarks);
    model.choose(Tool::Box);
    model.run(Command::OnlyChosen, Now);
    model.select(2);
    CHECK(model.meant(Command::Copy) == Command::Copy && model.meant(Command::Paste) == Command::PasteMarks);
    editor.run(Command::PasteMarks);
    CHECK(editor.color(2, 20, 20) == Red && editor.color(1, 20, 20) == 2 && editor.chosen() == std::vector<MarkId>{2});
    editor.run(Command::PasteMarks);
    CHECK(frameOf(model.clip().marks[2].mark).left == 22);
    editor.run(Command::CutMarks);
    CHECK(model.clip().marks.size() == 2 && editor.chosen().empty());
    editor.run(Command::Copy);
    CHECK(model.meant(Command::Paste) == Command::Paste);

    editor.click(10, 15);
    editor.run(Command::DuplicateMarks);
    CHECK(model.clip().marks.size() == 3 && editor.chosen() == std::vector<MarkId>{4});
    editor.run(Command::DeleteMarks);
    CHECK(model.clip().marks.size() == 2 && model.clip().frames.size() == 3 && !editor.isOn(Command::DeleteMarks));
}

void putsOneBeforeTheOther() {
    Editor editor(1);
    EditorModel& model = editor.model;
    model.choose(Tool::Box);
    editor.drag(10, 10, 40, 40);
    model.set(Setting::Color, Blue);
    model.marks().hand().letGo();
    editor.drag(20, 20, 60, 60);
    model.set(Setting::Color, Red);
    CHECK(editor.color(0, 30, 30) == Red && !editor.isOn(Command::ShowInAll));
    editor.run(Command::ToBack);
    CHECK(editor.color(0, 30, 30) == Blue);
    editor.run(Command::ToFront);
    CHECK(editor.color(0, 30, 30) == Red);
}

void movesThemWithKeys() {
    Editor editor(2);
    EditorModel& model = editor.model;
    model.choose(Tool::Box);
    editor.drag(10, 10, 30, 30);
    editor.drag(50, 50, 70, 70);
    model.choose(Tool::Select);
    CHECK(model.chooseNextMark(true) == false && model.chooseNextMark(true) && editor.chosen() == std::vector<MarkId>{1});
    for (int i = 0; i < 5; ++i) {
        model.marks().hand().nudge(1, 0);
    }
    CHECK(model.chooseNextMark(true));
    model.marks().hand().nudge(0, 3);
    CHECK(frameOf(model.clip().marks[0].mark).left == 15 && frameOf(model.clip().marks[1].mark).top == 53);
    editor.run(Command::Undo);
    CHECK(frameOf(model.clip().marks[0].mark).left == 15 && frameOf(model.clip().marks[1].mark).top == 50);
    editor.run(Command::Undo);
    CHECK(frameOf(model.clip().marks[0].mark).left == 10);

    // With a right click from one to the other
    model.chooseMarkAt(10, 20, 5);
    model.marks().hand().nudge(1, 0);
    model.chooseMarkAt(50, 60, 5);
    CHECK(editor.chosen() == std::vector<MarkId>{2});
    model.marks().hand().nudge(1, 0);
    CHECK(frameOf(model.clip().marks[0].mark).left == 11 && frameOf(model.clip().marks[1].mark).left == 51);
    editor.run(Command::Undo);
    CHECK(frameOf(model.clip().marks[0].mark).left == 11 && frameOf(model.clip().marks[1].mark).left == 50);
    model.chooseMarkAt(100, 5, 5);
    CHECK(editor.chosen().empty());
}

void letsGoWhenSomethingElseHappens() {
    Editor editor(3);
    EditorModel& model = editor.model;
    model.choose(Tool::Box);
    editor.run(Command::Play);
    CHECK(model.isPlaying());
    model.pressMarks({.x = 10, .y = 10}, 1, 5, false);
    model.marks().hand().move({.x = 40, .y = 40}, false);
    CHECK(!model.isPlaying() && model.marks().hand().isBusy());
    editor.run(Command::Delete);  // a key, while the button is down
    CHECK(!model.marks().hand().isBusy() && model.clip().marks.empty() && model.clip().frames.size() == 2);
    model.choose(Tool::Select);
    editor.run(Command::Play);
    editor.click(60, 60);
    CHECK(model.isPlaying());
}

void writesWords() {
    Editor editor(2);
    EditorModel& model = editor.model;
    model.choose(Tool::Words);
    CHECK(model.value(Setting::TextSize) == 24 && !model.isOn(Setting::Thickness));
    editor.click(10, 30);
    CHECK(model.marks().hand().writing() && model.marks().shownTool() == Tool::Words);
    model.set(Setting::TextSize, 30);
    model.set(Setting::Ground, Blue);
    model.marks().hand().endWriting(L"abc");
    const Mark& mark = model.clip().marks.at(0).mark;
    CHECK(mark.style.width == 30 && mark.style.fill == std::uint32_t{Blue} && frameOf(mark).width() == 30 && model.value(Setting::TextSize) == 30);
    editor.run(Command::Undo);
    CHECK(model.clip().marks.empty() && !model.hasUnsavedChanges());
}

void goesOnWithASavedOne() {
    Editor first(2);
    first.model.choose(Tool::Box);
    first.drag(10, 10, 30, 30);
    EditorModel again(recorded(2), first.model.clip(), paint());
    again.choose(Tool::Box);
    again.pressMarks({.x = 50, .y = 50}, 1, 5, false);
    again.marks().hand().move({.x = 70, .y = 70}, false);
    again.marks().hand().release(true);
    CHECK(again.clip().marks.size() == 2 && again.clip().marks[1].mark.id == 2);
}

}  // namespace

int main() {
    hasNoToolsWithoutAPainter();
    putsMarksWhereTheyAreMeant();
    putsAnotherPictureOnAllFrames();
    changesTheirLook();
    picksColors();
    copiesMarksOrFrames();
    putsOneBeforeTheOther();
    movesThemWithKeys();
    letsGoWhenSomethingElseHappens();
    writesWords();
    goesOnWithASavedOne();
    return snip::test::checkResult();
}
