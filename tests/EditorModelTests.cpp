#include "Check.h"
#include "GifSamples.h"
#include "recorder/FrameRenderer.h"
#include "recorder/editor/EditorModel.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <system_error>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::CropGrip;
using snip::Image;
using Time = EditorModel::Time;

namespace {

constexpr std::uint32_t Width = 120;
constexpr std::uint32_t Height = 80;
constexpr Time Now = 50s;

// Frame i has the color i + 1 and shows for i + 2 hundredths. The pointer is in all of them.
Clip recorded(std::uint32_t frames) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(Width, Height);
    const auto pointer = whiteSquare(2);
    for (std::uint32_t i = 0; i < frames; ++i) {
        clip.frames.push_back(
            {.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(Width, Height, i + 1))),
             .pointer = {.shape = pointer, .left = 100, .top = 70},
             .delay = Hundredths{static_cast<int>(i) + 2}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = Width, .bottom = Height};
    return clip;
}

Rgb colorOf(const EditorModel& model, std::size_t frame, std::uint32_t x = 0, std::uint32_t y = 0) {
    const Clip& clip = model.clip();
    return colorAt(FrameRenderer(clip).render(clip.frames.at(frame)), x, y);
}

std::vector<Rgb> colorsOf(const EditorModel& model) {
    std::vector<Rgb> colors;
    for (std::size_t i = 0; i < model.clip().frames.size(); ++i) {
        colors.push_back(colorOf(model, i));
    }
    return colors;
}

bool isOn(const EditorModel& model, Command command) { return model.look(command).isOn; }
bool isSelected(const EditorModel& model, std::size_t first, std::size_t count) {
    return model.selection() == std::vector{FrameRange{.first = first, .count = count}};
}

void selectsFrames() {
    EditorModel model(recorded(6));
    CHECK(isSelected(model, 0, 1));
    model.select(3);
    model.select(1, true);
    CHECK(isSelected(model, 1, 3) && model.current() == 1);
    model.select(5, true);  // from where it began, not from where it was
    CHECK(isSelected(model, 3, 3) && model.current() == 5);
    model.select(99);
    CHECK(isSelected(model, 5, 1));
    CHECK(!isOn(model, Command::NextFrame) && isOn(model, Command::PreviousFrame));
    model.run(Command::NextFrame, Now);
    CHECK(model.current() == 5);
    model.run(Command::PreviousFrame, Now);
    CHECK(isSelected(model, 4, 1));
    model.selectAll();
    CHECK(isSelected(model, 0, 6) && !isOn(model, Command::Delete));
}

void editsFramesThatAreApart() {
    EditorModel model(recorded(8));
    model.choose({{.first = 6, .count = 5}, {.first = 1}, {.first = 2}, {.first = 20}, {.first = 4}}, 4);
    CHECK((model.selection() == std::vector<FrameRange>{{.first = 1, .count = 2}, {.first = 4}, {.first = 6, .count = 2}}));
    CHECK(model.current() == 4 && model.selectedCount() == 5);
    CHECK(model.look(Command::Delete).words == L"Delete 5 frames" && !model.delay());

    model.setDelay(Hundredths{30});
    CHECK(model.delay() == Hundredths{30} && model.clip().frames[3].delay == Hundredths{5} &&
          model.clip().frames[7].delay == Hundredths{30});
    model.run(Command::Freeze, Now);
    model.beginStroke({5, 5});
    model.endStroke(true);
    model.run(Command::Done, Now);
    CHECK(colorsOf(model) == std::vector<Rgb>({1, 1, 1, 4, 4, 6, 6, 6}));  // each as the one before its own
    model.run(Command::Undo, Now);
    CHECK(model.selection().size() == 3);
    model.run(Command::Delete, Now);
    CHECK(colorsOf(model) == std::vector<Rgb>({1, 4, 6}) && isSelected(model, 1, 1));

    model.run(Command::Undo, Now);
    model.choose({{.first = 2}, {.first = 5, .count = 3}}, 5);
    model.run(Command::Redo, Now);  // only three are left, and the third is one of them
    CHECK(isSelected(model, 2, 1) && model.current() == 2);
    model.choose({}, 1);
    CHECK(isSelected(model, 1, 1));
    model.choose({{.first = 0, .count = 3}}, 1);
    CHECK(!isOn(model, Command::Delete));
}

void deletesFrames() {
    EditorModel model(recorded(6));
    CHECK(model.look(Command::Delete).words == L"Delete frame");
    model.select(1);
    model.select(3, true);
    CHECK(model.look(Command::Delete).words == L"Delete 3 frames");
    model.run(Command::Delete, Now);
    CHECK(colorsOf(model) == std::vector<Rgb>({1, 5, 6}) && isSelected(model, 1, 1));
    model.select(2);
    model.run(Command::Delete, Now);
    CHECK(isSelected(model, 1, 1));
    model.run(Command::Undo, Now);
    model.run(Command::Undo, Now);
    CHECK(model.clip().frames.size() == 6 && !isOn(model, Command::Undo));
    model.select(5);
    model.run(Command::Redo, Now);
    CHECK(model.clip().frames.size() == 3 && isSelected(model, 2, 1));  // the sixth is gone

    model.run(Command::DeleteEveryOther, Now);
    CHECK(colorsOf(model) == std::vector<Rgb>({1, 6}) && isSelected(model, 1, 1));
}

void changesHowLongFramesShow() {
    EditorModel model(recorded(4));
    CHECK(model.delay() == Hundredths{2});
    model.select(2, true);
    CHECK(!model.delay());
    model.setDelay(Hundredths{50});
    CHECK(model.delay() == Hundredths{50});
    model.setDelay(Hundredths{0});
    CHECK(model.delay() == Hundredths{2});
    model.setDelay(Hundredths{1'000'000});
    CHECK(model.delay() == Hundredths{65535});
    CHECK(model.clip().frames[3].delay == Hundredths{5});
}

void nudgesInOneStep() {
    EditorModel model(recorded(4));
    model.select(1, true);
    for (int i = 0; i < 20; ++i) {
        model.nudgeDelay(Hundredths{1});
    }
    CHECK(model.delay() == Hundredths{23});  // from the current one, which had 3
    model.run(Command::Undo, Now);
    CHECK(model.clip().frames[0].delay == Hundredths{2} && !isOn(model, Command::Undo));
    model.run(Command::Redo, Now);
    model.nudgeDelay(Hundredths{1});  // a new step after that
    model.run(Command::Undo, Now);
    CHECK(model.delay() == Hundredths{23});

    model.select(2);
    model.nudgeDelay(Hundredths{1});
    model.nudgeDelay(Hundredths{-1});  // back again, so nothing was changed
    model.nudgeDelay(Hundredths{-1});
    CHECK(model.delay() == Hundredths{3});
    model.run(Command::Undo, Now);
    CHECK(model.delay() == Hundredths{4});
    model.run(Command::Undo, Now);
    CHECK(!isOn(model, Command::Undo) && !model.hasUnsavedChanges());
    model.select(0);
    model.nudgeDelay(Hundredths{-1});  // it can't be shorter
    CHECK(!isOn(model, Command::Undo));
}

void changesTheSpeedOfAllOfIt() {
    EditorModel model(recorded(6));  // 2, 3, 4, 5, 6 and 7 hundredths
    model.changeSpeed(50);
    CHECK(model.clip().length() == Hundredths{54} && model.clip().frames.size() == 6);
    model.changeSpeed(100);  // not one of the choices
    model.changeSpeed(75);   // from what it is now
    CHECK(model.clip().length() == Hundredths{72});
    model.run(Command::Undo, Now);
    model.run(Command::Undo, Now);
    CHECK(model.clip().length() == Hundredths{27} && !isOn(model, Command::Undo));

    // The second and the fourth frame go, and the third stays the one that shows.
    model.selectAll();
    model.select(2);
    model.changeSpeed(200);
    CHECK(model.clip().length() == Hundredths{14} && colorsOf(model).front() == 1);
    const auto left = colorsOf(model);
    CHECK(left.size() < 6 && left[model.current()] <= 3 && model.selectedCount() == 1);
    model.run(Command::Crop, Now);
    CHECK(!isOn(model, Command::Speed));
    const Clip before = model.clip();
    model.changeSpeed(50);
    CHECK(model.clip() == before);
}

void playsAtTheRightTimes() {
    EditorModel model(recorded(3));  // 20, 30 and 40 ms
    CHECK(!model.play(Now) && model.look(Command::Play).words == L"Play");
    model.select(1, true);
    model.select(0);
    model.select(1, true);
    model.run(Command::Play, Now);
    CHECK(isSelected(model, 1, 1) && model.look(Command::Delete).words == L"Delete frame");
    model.select(0);
    model.run(Command::Play, Now);
    CHECK(model.look(Command::Play).words == L"Pause");
    CHECK(model.play(Now) == Now + 20ms && model.current() == 0);
    CHECK(model.play(Now + 20ms) == Now + 50ms && model.current() == 1);
    CHECK(model.play(Now + 55ms) == Now + 90ms && model.current() == 2);  // a late call changes no later time
    CHECK(model.play(Now + 90ms) == Now + 110ms && model.current() == 0);
    CHECK(model.play(Now + 9h + 25ms) == Now + 9h + 50ms && model.current() == 1);  // 9 hours are whole rounds
    model.run(Command::Play, Now + 9h);
    CHECK(!model.isPlaying() && model.current() == 1);

    model.run(Command::PlayBackAndForth, Now);
    CHECK(model.look(Command::PlayBackAndForth).isChecked);
    model.select(2);
    model.run(Command::Play, Now);
    std::vector<std::size_t> seen;
    Time time = Now;
    for (int i = 0; i < 6; ++i) {
        const auto next = model.play(time);
        seen.push_back(model.current());
        time = next.value();
    }
    CHECK(seen == std::vector<std::size_t>({2, 1, 0, 1, 2, 1}));
    model.run(Command::Delete, Now);  // an edit ends it
    CHECK(!model.isPlaying());
    CHECK(!isOn(model, Command::PlayBackAndForth));
}

void trimsBothEnds() {
    EditorModel model(recorded(6));
    model.dragTrim(TrimEnd::Start, 2);
    CHECK(model.kept().first == 2 && model.kept().count == 4 && model.current() == 2);
    model.dragTrim(TrimEnd::Start, 1);
    model.endTrim(false);
    CHECK(model.kept().count == 6 && !isOn(model, Command::Undo));

    model.dragTrim(TrimEnd::Start, 3);
    model.dragTrim(TrimEnd::Start, 1);
    model.endTrim(true);
    model.dragTrim(TrimEnd::End, 99);
    model.dragTrim(TrimEnd::End, 3);
    CHECK(model.current() == 3);
    model.endTrim(true);
    CHECK(colorsOf(model) == std::vector<Rgb>({2, 3, 4, 5}) && model.current() == 3);
    model.run(Command::Undo, Now);  // each drag is one step
    CHECK(model.clip().frames.size() == 5);
    model.dragTrim(TrimEnd::End, 0);
    model.dragTrim(TrimEnd::Start, 4);  // the ends can't cross
    model.endTrim(true);
    CHECK(colorsOf(model) == std::vector<Rgb>({2}));

    EditorModel interrupted(recorded(6));  // Delete is pressed during the drag
    interrupted.dragTrim(TrimEnd::End, 4);
    interrupted.run(Command::Delete, Now);
    CHECK(interrupted.kept().count == 5);
    interrupted.endTrim(true);
    CHECK(colorsOf(interrupted) == std::vector<Rgb>({1, 2, 3, 4, 6}));
}

void crops() {
    EditorModel model(recorded(3));
    model.resize(50);
    model.resize(33);  // not one of the choices
    CHECK(model.clip().view.percent() == 50);
    model.run(Command::Crop, Now);
    CHECK(model.mode() == Mode::Cropping && model.look(Command::Crop).isChecked);
    CHECK(model.shownView().percent() == 100 && model.shownView().crop.width() == Width);
    for (const Command off : {Command::Undo, Command::Delete, Command::Freeze, Command::Resize, Command::Save, Command::Copy}) {
        CHECK(!isOn(model, off));
    }
    CHECK(isOn(model, Command::Done) && isOn(model, Command::Cancel) && isOn(model, Command::NextFrame));
    model.dragCrop(model.cropFrame(), CropGrip::TopLeft, 10, 20);
    model.dragCrop(model.cropFrame(), CropGrip::BottomRight, -30, -5);
    const Area frame{10, 20, 90, 75};
    CHECK(model.cropFrame() == frame);
    model.dragCrop(frame, CropGrip::Whole, 500, -500);
    CHECK(model.cropFrame() == Area(40, 0, 120, 55));
    model.run(Command::Cancel, Now);
    CHECK(model.clip().view.crop.width() == Width && !isOn(model, Command::Done));

    model.run(Command::Crop, Now);
    CHECK(model.cropFrame().width() == Width);  // it begins with what is
    model.setCropFrame(frame);
    model.run(Command::Done, Now);
    CHECK(model.clip().view.crop == frame && model.clip().view.width() == 40);
    model.run(Command::Undo, Now);
    CHECK(model.clip().view.crop.width() == Width && model.clip().view.percent() == 50);
    model.run(Command::Crop, Now);
    model.run(Command::Done, Now);
    CHECK(isOn(model, Command::Redo));  // nothing was cropped, so that was no step
}

void neverLosesTheCropFrame() {
    std::mt19937 numbers(4);
    const auto below = [&](int limit) { return static_cast<int>(numbers() % static_cast<unsigned>(limit)); };
    Area frame{0, 0, 1, Height};  // one pixel wide, as an old crop can be
    const snip::Rect picture{0, 0, Width, Height};
    for (int i = 0; i < 20'000; ++i) {
        frame = asArea(snip::draggedCrop(asRect(frame), static_cast<CropGrip>(below(9)), below(300) - 150, below(200) - 100, picture));
        CHECK(!frame.empty() && frame.right <= Width && frame.bottom <= Height);
    }
    CHECK(frame.width() >= 8 && frame.height() >= 8);
}

void freezesStrokeByStroke() {
    EditorModel model(recorded(4));
    model.select(1);
    model.select(2, true);
    model.beginStroke({5, 5});  // not freezing yet
    CHECK(model.stroke() == nullptr);
    model.run(Command::Freeze, Now);
    CHECK(model.look(Command::Freeze).name == L"Freeze part of the picture" && !isOn(model, Command::Play));
    model.setBrushSize(10);

    model.beginStroke({20, 20});
    CHECK(model.stroke()->contains(20, 20) && !model.stroke()->contains(40, 20));
    model.moveStroke({40, 20});
    CHECK(model.stroke()->contains(30, 20));
    model.endStroke(true);
    CHECK(colorOf(model, 1, 30, 20) == 1 && colorOf(model, 2, 30, 20) == 1 && colorOf(model, 3, 30, 20) == 4);
    CHECK(colorOf(model, 1, 30, 40) == 2);

    model.beginStroke({60, 60});
    model.endStroke(false);
    CHECK(colorOf(model, 1, 60, 60) == 2);
    model.beginStroke({60, 60});
    model.endStroke(true);
    CHECK(colorOf(model, 1, 60, 60) == 1);
    model.run(Command::Undo, Now);
    CHECK(colorOf(model, 1, 60, 60) == 2 && colorOf(model, 1, 30, 20) == 1);
    model.run(Command::Redo, Now);
    CHECK(!isOn(model, Command::Redo));

    model.beginStroke({30, 20});  // over what is frozen already
    model.endStroke(true);
    model.run(Command::Undo, Now);
    CHECK(colorOf(model, 1, 60, 60) == 2);  // that was no step
    model.run(Command::Cancel, Now);
    CHECK(colorOf(model, 1, 30, 20) == 2 && !isOn(model, Command::Undo));

    // Cancel takes back only what was painted since.
    model.run(Command::ShowPointer, Now);
    model.run(Command::Freeze, Now);
    CHECK(!isOn(model, Command::Undo) && !model.isForAll());
    model.beginStroke({30, 20});
    model.endStroke(true);
    model.run(Command::Done, Now);
    CHECK(colorOf(model, 1, 30, 20) == 1 && isOn(model, Command::Undo));
}

// Six frames of a color each. Under the blur they are the same, so they can become one.
void blursAPlaceInAllFrames() {
    const Clip start = recorded(6);
    EditorModel model(start);
    const Area whole = start.store->area();
    model.select(4);
    model.run(Command::Blur, Now);
    CHECK(model.mode() == Mode::Blurring && model.isForAll() && model.look(Command::Blur).isChecked);
    CHECK(!isOn(model, Command::Undo) && !isOn(model, Command::Play) && !isOn(model, Command::Freeze));
    model.beginStroke({20, 20});
    CHECK(model.isDragging() && !model.hiding());
    model.moveStroke({21, 22});
    model.endStroke(true);
    CHECK(model.clip() == start && !model.isDragging());  // that was a click
    model.beginStroke({40, 30});
    model.moveStroke({19.5, 9.5});  // in any direction
    CHECK((model.hiding() == Area{19, 9, 40, 30}));
    model.endStroke(false);
    CHECK(model.clip() == start);

    model.beginStroke({20, 10});
    model.moveStroke({40, 30});
    model.endStroke(true, 5);
    CHECK(model.clip().hides && model.clip().frames.size() == 6 && model.current() == 4 && isOn(model, Command::Undo));
    // All of the picture: nothing is left to tell the frames apart.
    model.beginStroke({-50, -50});
    model.moveStroke({5000, 5000});
    CHECK(model.hiding() == whole);
    model.endStroke(true, 6);
    CHECK(model.clip().frames.size() == 1 && model.clip().length() == start.length() && isSelected(model, 0, 1));
    model.run(Command::Undo, Now);
    CHECK(model.clip().frames.size() == 6 && model.current() == 4 && isSelected(model, 4, 1));  // as before it
    model.run(Command::Redo, Now);
    CHECK(model.clip().frames.size() == 1 && isSelected(model, 0, 1));
    model.run(Command::Cancel, Now);
    CHECK(model.clip() == start && model.mode() == Mode::Usual && model.current() == 4 && !model.hasUnsavedChanges());
}

// Three chosen frames become one. They are still what was meant, and not the whole GIF.
void blursOnlyTheChosenFrames() {
    const Clip start = recorded(6);
    EditorModel model(start);
    model.select(1);
    model.select(3, true);
    model.run(Command::Blur, Now);
    CHECK(!model.isForAll());
    model.beginStroke({0, 0});
    model.moveStroke({5000, 5000});
    model.endStroke(true, 1);
    CHECK(model.clip().frames.size() == 4 && isSelected(model, 1, 1) && model.current() == 1 && !model.isForAll());
    const auto others = colorsOf(model);
    CHECK(others[0] == 1 && others[2] == 5 && others[3] == 6);
    model.beginStroke({10, 10});
    model.moveStroke({30, 30});
    model.endStroke(true, 2);
    CHECK(colorsOf(model)[0] == 1 && colorsOf(model)[2] == 5 && model.clip().frames.size() == 4);
    model.run(Command::Done, Now);
    CHECK(model.mode() == Mode::Usual && model.clip().hides && model.clip().length() == start.length());
    model.run(Command::Blur, Now);  // which begins with one chosen frame, as anywhere else
    CHECK(model.isForAll());
    model.run(Command::Cancel, Now);
    model.run(Command::Undo, Now);
    model.run(Command::Undo, Now);
    CHECK(model.clip() == start && !model.clip().hides);

    model.select(2);  // from now on somebody means one frame, and so all of them
    CHECK(model.isForAll());
    EditorModel single(recorded(1));
    CHECK(isOn(single, Command::Blur) && !isOn(single, Command::Freeze));
}

// Room for what was recorded, and for nothing more.
class FullDisk final : public BlockSource {
public:
    std::span<std::byte> newBlock() override {
        if (!room_.empty()) {
            throw std::system_error(std::make_error_code(std::errc::no_space_on_device));
        }
        room_.resize(1500);
        return room_;
    }

private:
    std::vector<std::byte> room_;
};

// Then nothing may look as if it were hidden.
void hidesNothingOnAFullDisk() {
    Clip start = recorded(3);
    start.store = std::make_shared<PictureStore>(Width, Height, std::make_unique<FullDisk>());
    for (std::uint32_t i = 0; i < 3; ++i) {
        start.frames[i].picture = std::make_shared<const StoredPicture>(start.store->add(plain(Width, Height, i + 1)));
    }
    EditorModel model(start);
    model.run(Command::Blur, Now);
    for (int i = 0; i < 2; ++i) {
        model.beginStroke({0, 0});
        model.moveStroke({5000, 5000});
        CHECK(throws<std::system_error>([&] { model.endStroke(true, 1); }));
        CHECK(model.clip() == start && !model.clip().hides && !model.isDragging() && !isOn(model, Command::Undo));
    }
    model.run(Command::Done, Now);
    CHECK(model.mode() == Mode::Usual && !model.hasUnsavedChanges());
}

void showsWhatChanged() {
    EditorModel model(recorded(3));
    CHECK(!model.comparedWith());
    model.run(Command::ShowChanges, Now);  // nothing is before the first, so it goes on to the second
    CHECK(model.look(Command::ShowChanges).isChecked && model.comparedWith() == 0U && isSelected(model, 1, 1));
    model.select(0);
    CHECK(!model.comparedWith());
    model.run(Command::ShowChanges, Now);
    CHECK(model.current() == 0);  // turned off it stays where it is
    model.select(2);
    model.run(Command::ShowChanges, Now);
    CHECK(model.comparedWith() == 1U && model.current() == 2);
    CHECK(!isOn(model, Command::Undo) && !model.hasUnsavedChanges());  // it only shows

    EditorModel playing(recorded(3));
    playing.run(Command::Play, Now);
    playing.run(Command::ShowChanges, Now);
    CHECK(playing.isPlaying() && playing.current() == 0);
}

// Nobody who has only opened the editor and paints means a single frame.
void freezesTheWholeGifFromOneFrame() {
    const auto colorsAt = [](const EditorModel& model, std::uint32_t x) {
        std::vector<Rgb> colors;
        for (std::size_t i = 0; i < model.clip().frames.size(); ++i) {
            colors.push_back(colorOf(model, i, x, 5));
        }
        return colors;
    };
    const auto paintAt = [](EditorModel& model, double x) {
        model.beginStroke({x, 5});
        model.endStroke(true);
    };
    EditorModel model(recorded(4));
    model.setBrushSize(10);
    model.run(Command::Freeze, Now);
    CHECK(model.current() == 0 && model.isForAll());
    paintAt(model, 5);
    CHECK(colorsAt(model, 5) == std::vector<Rgb>({1, 1, 1, 1}) && colorsAt(model, 50) == std::vector<Rgb>({1, 2, 3, 4}));

    model.select(2);  // from any other frame it is what that one shows, also in those before it
    paintAt(model, 50);
    CHECK(colorsAt(model, 50) == std::vector<Rgb>({3, 3, 3, 3}) && colorsAt(model, 5) == std::vector<Rgb>({1, 1, 1, 1}));
    model.run(Command::Undo, Now);
    CHECK(colorsAt(model, 50) == std::vector<Rgb>({1, 2, 3, 4}) && isOn(model, Command::Undo));

    model.select(1);
    model.select(2, true);
    CHECK(!model.isForAll());
    paintAt(model, 80);  // several keep what was there before them
    CHECK(colorsAt(model, 80) == std::vector<Rgb>({1, 1, 1, 4}));
    model.selectAll();
    paintAt(model, 100);
    CHECK(colorsAt(model, 100) == std::vector<Rgb>({1, 1, 1, 1}));
    model.run(Command::Cancel, Now);
    CHECK(!model.hasUnsavedChanges() && !isOn(model, Command::Undo));
}

// A button that can't be used and still looks chosen would say that it does something.
void showsNothingAsChosenThatIsOff() {
    Clip clip = recorded(3);
    for (ClipFrame& frame : clip.frames) {
        frame.pointer = {};
    }
    EditorModel model(clip);
    CHECK(model.clip().view.showsPointer);
    CHECK(!isOn(model, Command::ShowPointer) && !model.look(Command::ShowPointer).isChecked);

    EditorModel shorter(recorded(3));
    CHECK(shorter.look(Command::ShowPointer).isChecked);
    shorter.run(Command::PlayBackAndForth, Now);
    shorter.run(Command::ShowChanges, Now);
    shorter.run(Command::Delete, Now);
    CHECK(!shorter.look(Command::PlayBackAndForth).isChecked && shorter.look(Command::ShowChanges).isChecked);
    shorter.run(Command::Delete, Now);
    CHECK(!shorter.look(Command::ShowChanges).isChecked && !shorter.comparedWith());
    shorter.run(Command::Undo, Now);
    shorter.run(Command::Undo, Now);
    CHECK(shorter.look(Command::PlayBackAndForth).isChecked && shorter.look(Command::ShowChanges).isChecked);
}

void knowsWhatIsNotSaved() {
    EditorModel model(recorded(3));
    CHECK(!model.hasUnsavedChanges());
    model.run(Command::ShowPointer, Now);
    CHECK(model.hasUnsavedChanges() && !model.look(Command::ShowPointer).isChecked);
    model.run(Command::Undo, Now);
    CHECK(!model.hasUnsavedChanges());
    model.run(Command::Delete, Now);
    const Clip saving = model.clip();
    model.run(Command::Delete, Now);  // goes on while it is being saved
    model.markSaved(saving);
    CHECK(model.hasUnsavedChanges());
    model.run(Command::Undo, Now);
    CHECK(!model.hasUnsavedChanges());
}

// The second time a GIF is edited.
void goesOnFromWhatWasSaved() {
    const Clip start = recorded(5);
    Clip edited = start;
    edited.remove({.first = 1, .count = 2});
    edited.view.scaleTo(50);
    EditorModel model(start, edited);
    CHECK(model.clip() == edited && !model.hasUnsavedChanges() && !isOn(model, Command::Redo));
    CHECK(isSelected(model, 0, 1) && colorsOf(model) == std::vector<Rgb>({1, 4, 5}));
    model.run(Command::Delete, Now);
    model.run(Command::Undo, Now);
    CHECK(!model.hasUnsavedChanges());
    model.run(Command::Undo, Now);  // everything that was recorded is still there
    CHECK(model.clip() == start && model.hasUnsavedChanges() && !isOn(model, Command::Undo));
    model.run(Command::Redo, Now);
    CHECK(model.clip() == edited && !model.hasUnsavedChanges());

    const EditorModel undone(start, start);
    CHECK(!undone.hasUnsavedChanges() && !isOn(undone, Command::Undo));
}

void staysCalmWithOneFrame() {
    EditorModel model(recorded(1));
    for (const Command off : {Command::Delete, Command::DeleteEveryOther, Command::Speed, Command::PlayBackAndForth, Command::Play,
                              Command::NextFrame, Command::PreviousFrame, Command::ShowChanges, Command::Undo, Command::Freeze}) {
        CHECK(!isOn(model, off));
        model.run(off, Now);
    }
    CHECK(model.mode() == Mode::Usual);
    CHECK(!isOn(model, Command::Undo) && !model.hasUnsavedChanges());
}

// Anything a person can do, in any order. Whatever they did can be undone to the start.
void standsAnyOrder() {
    std::mt19937 numbers(9);
    const auto below = [&](int limit) { return static_cast<int>(numbers() % static_cast<unsigned>(limit)); };
    for (int round = 0; round < 30; ++round) {
        const Clip start = recorded(static_cast<std::uint32_t>(1 + below(12)));
        EditorModel model(start);
        Time time = Now;
        for (int i = 0; i < 200; ++i) {
            time += std::chrono::milliseconds(below(60));
            switch (below(11)) {
                case 0: model.select(static_cast<std::size_t>(below(14)), below(2) == 0); break;
                case 1: model.setDelay(Hundredths{below(100)}); break;
                case 2: model.dragTrim(below(2) == 0 ? TrimEnd::Start : TrimEnd::End, static_cast<std::size_t>(below(14))); break;
                case 3: model.endTrim(below(4) != 0); break;
                case 4: model.dragCrop(model.cropFrame(), static_cast<CropGrip>(below(9)), below(60) - 30, below(60) - 30); break;
                case 5:
                    model.beginStroke({static_cast<double>(below(140)), static_cast<double>(below(90))});
                    model.moveStroke({static_cast<double>(below(140)), static_cast<double>(below(90))});
                    break;
                case 6: model.endStroke(below(4) != 0, static_cast<std::uint64_t>(i)); break;
                case 7: (void)model.play(time); break;
                case 9: model.nudgeDelay(Hundredths{below(5) - 2}); break;
                case 8:
                    model.choose({{.first = static_cast<std::size_t>(below(14)), .count = static_cast<std::size_t>(below(3))},
                                  {.first = static_cast<std::size_t>(below(14))}},
                                 static_cast<std::size_t>(below(14)));
                    break;
                default: model.run(static_cast<Command>(below(19)), time); break;
            }
            const Clip& clip = model.clip();
            CHECK(!clip.frames.empty() && model.current() < clip.frames.size());
            std::size_t end = 0;
            for (const FrameRange& chosen : model.selection()) {
                CHECK(chosen.count > 0 && (end == 0 || chosen.first > end));
                end = chosen.first + chosen.count;
            }
            CHECK(end > 0 && end <= clip.frames.size());
            CHECK(model.kept().first + model.kept().count <= clip.frames.size());
            CHECK(!clip.view.crop.empty() && clip.view.crop.right <= Width && clip.view.crop.bottom <= Height);
        }
        model.run(Command::Done, time);
        while (isOn(model, Command::Undo)) {
            model.run(Command::Undo, time);
        }
        CHECK(model.clip() == start && !model.hasUnsavedChanges());
    }
}

}  // namespace

int main() {
    selectsFrames();
    editsFramesThatAreApart();
    deletesFrames();
    changesHowLongFramesShow();
    nudgesInOneStep();
    changesTheSpeedOfAllOfIt();
    playsAtTheRightTimes();
    trimsBothEnds();
    crops();
    neverLosesTheCropFrame();
    freezesStrokeByStroke();
    blursAPlaceInAllFrames();
    blursOnlyTheChosenFrames();
    hidesNothingOnAFullDisk();
    showsWhatChanged();
    knowsWhatIsNotSaved();
    freezesTheWholeGifFromOneFrame();
    showsNothingAsChosenThatIsOff();
    goesOnFromWhatWasSaved();
    staysCalmWithOneFrame();
    standsAnyOrder();
    return checkResult();
}
