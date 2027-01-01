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
using Delay = std::optional<std::int32_t>;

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
Delay delayOf(const EditorModel& model) { return model.value(Setting::Delay); }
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
    model.run(Command::SelectAll, Now);
    CHECK(isSelected(model, 0, 6) && !isOn(model, Command::Delete));
}

void editsFramesThatAreApart() {
    EditorModel model(recorded(8));
    model.choose({{.first = 6, .count = 5}, {.first = 1}, {.first = 2}, {.first = 20}, {.first = 4}}, 4);
    CHECK((model.selection() == std::vector<FrameRange>{{.first = 1, .count = 2}, {.first = 4}, {.first = 6, .count = 2}}));
    CHECK(model.current() == 4 && model.selectedCount() == 5);
    CHECK(model.look(Command::Delete).name == L"Delete 5 frames" && !delayOf(model));

    model.set(Setting::Delay, 30);
    CHECK(delayOf(model) == 30 && model.clip().frames[3].delay == Hundredths{5} &&
          model.clip().frames[7].delay == Hundredths{30});
    model.choose(Tool::Freeze);
    model.beginStroke({5, 5});
    model.endStroke(true);
    model.choose(Tool::Select);
    CHECK(colorsOf(model) == std::vector<Rgb>({1, 1, 1, 4, 4, 6, 6, 6}));  // each as the one before its own
    model.run(Command::Undo, Now);
    CHECK(model.selection().size() == 3);
    model.run(Command::Delete, Now);
    CHECK(colorsOf(model) == std::vector<Rgb>({1, 4, 6}) && isSelected(model, 1, 1));

    model.run(Command::Undo, Now);
    CHECK(model.selection().size() == 3 && model.current() == 4);  // what came back is chosen
    model.choose({{.first = 2}, {.first = 5, .count = 3}}, 5);
    model.run(Command::Redo, Now);
    CHECK(isSelected(model, 1, 1) && model.current() == 1);  // where it was after it the first time
    model.choose({}, 1);
    CHECK(isSelected(model, 1, 1));
    model.choose({{.first = 0, .count = 3}}, 1);
    CHECK(!isOn(model, Command::Delete));
}

void deletesFrames() {
    EditorModel model(recorded(6));
    CHECK(model.look(Command::Delete).name == L"Delete frame");
    model.select(1);
    model.select(3, true);
    CHECK(model.look(Command::Delete).name == L"Delete 3 frames");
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
    CHECK(model.clip().frames.size() == 3 && isSelected(model, 1, 1));
    model.select(2);
    model.run(Command::DeleteEveryOther, Now);
    CHECK(colorsOf(model) == std::vector<Rgb>({1, 6}) && isSelected(model, 1, 1));
}

void changesHowLongFramesShow() {
    EditorModel model(recorded(4));
    CHECK(delayOf(model) == 2);
    model.select(2, true);
    CHECK(!delayOf(model));
    model.set(Setting::Delay, 50);
    CHECK(delayOf(model) == 50);
    model.set(Setting::Delay, 0);
    CHECK(delayOf(model) == 2);
    model.set(Setting::Delay, 1'000'000);
    CHECK(delayOf(model) == 65535);
    CHECK(model.clip().frames[3].delay == Hundredths{5});
}

void nudgesInOneStep() {
    EditorModel model(recorded(4));
    model.select(1, true);
    for (int i = 0; i < 20; ++i) {
        model.nudge(Setting::Delay, 1);
    }
    CHECK(delayOf(model) == 23);  // from the current one, which had 3
    model.run(Command::Undo, Now);
    CHECK(model.clip().frames[0].delay == Hundredths{2} && !isOn(model, Command::Undo));
    model.run(Command::Redo, Now);
    model.nudge(Setting::Delay, 1);  // a new step after that
    model.run(Command::Undo, Now);
    CHECK(delayOf(model) == 23);

    model.select(2);
    model.nudge(Setting::Delay, 1);
    model.nudge(Setting::Delay, -1);  // back again, so nothing was changed
    model.nudge(Setting::Delay, -1);
    CHECK(delayOf(model) == 3);
    model.run(Command::Undo, Now);
    CHECK(delayOf(model) == 4);
    model.run(Command::Undo, Now);
    CHECK(!isOn(model, Command::Undo) && !model.hasUnsavedChanges());
    model.select(0);
    model.nudge(Setting::Delay, -1);  // it can't be shorter
    CHECK(!isOn(model, Command::Undo));
}

void changesTheSpeedOfAllOfIt() {
    EditorModel model(recorded(6));  // 2, 3, 4, 5, 6 and 7 hundredths
    model.set(Setting::Speed, 50);
    CHECK(model.clip().length() == Hundredths{54} && model.clip().frames.size() == 6 && model.value(Setting::Speed) == 50);
    model.set(Setting::Speed, 400);
    CHECK(model.clip().length() == Hundredths{7} && model.clip().frames.size() == 3);
    model.set(Setting::Speed, 75);  // the frames that were too quick a moment ago are back
    CHECK(model.clip().length() == Hundredths{36} && model.clip().frames.size() == 6);
    model.settle();
    model.set(Setting::Speed, 50);
    model.run(Command::Undo, Now);
    CHECK(model.value(Setting::Speed) == 75);
    model.run(Command::Undo, Now);
    CHECK(model.clip().length() == Hundredths{27} && !isOn(model, Command::Undo));
    model.set(Setting::Speed, 1);
    CHECK(model.value(Setting::Speed) == model.limits(Setting::Speed).least);
    model.set(Setting::Speed, 100);  // as it was, so there is nothing to undo
    CHECK(!isOn(model, Command::Undo) && !model.hasUnsavedChanges());

    // The second and the fourth frame go, and the third stays the one that shows.
    model.select(2);
    model.set(Setting::Speed, 400);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 3, 5}) && isSelected(model, 1, 1));
    model.set(Setting::Speed, 100);
    CHECK(model.current() == 2);
}

// Fewer frames at the same speed.
void limitsTheFrameRate() {
    Clip start = recorded(12);
    for (ClipFrame& frame : start.frames) {
        frame.delay = Hundredths{5};
    }
    EditorModel model(start);
    CHECK(model.value(Setting::Rate) == 20);
    model.select(9);
    model.set(Setting::Rate, 10);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 3, 5, 7, 9, 11}) && model.clip().length() == Hundredths{60});
    CHECK(model.value(Setting::Rate) == 10 && isSelected(model, 4, 1));
    model.set(Setting::Rate, 5);
    model.set(Setting::Rate, 15);  // not from what 5 had left
    CHECK(model.clip().frames.size() == 9 && model.value(Setting::Rate) == 15 && model.clip().length() == Hundredths{60});
    model.set(Setting::Rate, 50);  // there are no more than were recorded
    CHECK(model.clip() == start && !isOn(model, Command::Undo) && model.current() == 9);
}

void playsAtTheRightTimes() {
    EditorModel model(recorded(3));  // 20, 30 and 40 ms
    CHECK(!model.play(Now) && model.look(Command::Play).words == L"Play");
    model.select(1, true);
    model.select(0);
    model.select(1, true);
    model.run(Command::Play, Now);
    CHECK(isSelected(model, 1, 1) && model.look(Command::Delete).name == L"Delete frame");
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
    model.set(Setting::Brightness, 20);  // it goes on, so that this can be seen
    CHECK(model.isPlaying() && model.play(time) > time);
    model.run(Command::ShowPointer, Now);
    CHECK(model.isPlaying());
    model.run(Command::Delete, Now);  // the frames are others after this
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
    model.set(Setting::Scale, 50);
    CHECK(model.clip().view.percent() == 50 && !model.hasCropToApply());
    CHECK(!isOn(model, Command::CancelCrop));
    model.choose(Tool::Crop);
    CHECK(model.tool() == Tool::Crop && model.look(Tool::Crop).isChecked && !model.look(Tool::Select).isChecked);
    CHECK(model.shownView().percent() == 100 && model.shownView().crop.width() == Width);
    CHECK(!isOn(model, Command::ApplyCrop) && isOn(model, Command::CancelCrop) && isOn(model, Command::NextFrame));
    model.dragCrop(model.cropFrame(), CropGrip::TopLeft, 10, 20);
    model.dragCrop(model.cropFrame(), CropGrip::BottomRight, -30, -5);
    const Area frame{10, 20, 90, 75};
    CHECK(model.cropFrame() == frame && model.hasCropToApply() && model.hasUnsavedChanges());
    model.dragCrop(frame, CropGrip::Whole, 500, -500);
    CHECK(model.cropFrame() == Area(40, 0, 120, 55));
    model.run(Command::CancelCrop, Now);
    CHECK(model.clip().view.crop.width() == Width && model.tool() == Tool::Select);

    model.choose(Tool::Crop);
    CHECK(model.cropFrame().width() == Width);  // it begins with what is
    model.dragCrop(Area{0, 0, 80, 55}, CropGrip::Whole, 10, 20);
    model.run(Command::ApplyCrop, Now);
    CHECK(model.clip().view.crop == frame && model.clip().view.width() == 40 && model.tool() == Tool::Select);
    model.run(Command::Undo, Now);
    CHECK(model.clip().view.crop.width() == Width && model.clip().view.percent() == 50);
    model.choose(Tool::Crop);
    model.choose(Tool::Select);
    CHECK(isOn(model, Command::Redo));  // nothing was cropped, so that was no step
}

// Nobody has to say that they are done with it first.
void cropsWithWhateverComesNext() {
    EditorModel model(recorded(4));
    const auto drag = [&] {
        model.choose(Tool::Crop);
        model.dragCrop(model.cropFrame(), CropGrip::TopLeft, 10, 10);
    };
    drag();
    model.select(2);  // only looking around
    CHECK(model.hasCropToApply() && model.tool() == Tool::Crop);
    model.run(Command::Delete, Now);
    CHECK(model.clip().view.crop == Area(10, 10, Width, Height) && model.clip().frames.size() == 3 && model.tool() == Tool::Select);
    model.run(Command::Undo, Now);
    CHECK(model.clip().view.crop.left == 10);
    model.run(Command::Undo, Now);
    CHECK(model.clip().view.crop.left == 0 && !isOn(model, Command::Undo));
    drag();
    CHECK(isOn(model, Command::Undo) && !isOn(model, Command::Redo));
    model.run(Command::Undo, Now);  // only what was dragged
    CHECK(model.tool() == Tool::Crop && !model.hasCropToApply() && isOn(model, Command::Redo));
    drag();
    model.choose(Tool::Blur);
    CHECK(model.clip().view.crop.left == 10 && model.tool() == Tool::Blur);

    // By numbers: a corner that moves takes the whole frame along.
    model.choose(Tool::Crop);
    model.set(Setting::CropWidth, 50);
    model.set(Setting::CropHeight, 40);
    model.set(Setting::CropLeft, 500);
    model.set(Setting::CropTop, 3);
    CHECK((model.cropFrame() == Area{Width - 50, 3, Width, 43}) && model.value(Setting::CropWidth) == 50);
    model.set(Setting::CropWidth, 500);
    CHECK(model.cropFrame().right == Width);
    model.set(Setting::Brightness, 10);
    CHECK(model.clip().view.crop.top == 3 && model.clip().view.colors.brightness == 10 && !model.isOn(Setting::CropLeft));
}

void changesTheSize() {
    EditorModel model(recorded(2));  // 120 x 80
    model.set(Setting::Width, 60);
    CHECK(model.clip().view.height() == 40 && model.value(Setting::Scale) == 50);
    model.set(Setting::Height, 160);
    CHECK(model.clip().view.width() == 240);
    model.run(Command::KeepShape, Now);
    CHECK(!model.look(Command::KeepShape).isChecked);
    model.set(Setting::Width, 30);
    CHECK(model.clip().view.width() == 30 && model.clip().view.height() == 160);
    model.set(Setting::Width, 1'000'000);
    CHECK(model.value(Setting::Width) == model.limits(Setting::Width).most);
    model.set(Setting::Scale, 100);
    CHECK(!model.clip().view.size);
    model.run(Command::Sharp, Now);
    CHECK(model.clip().view.isSharp && model.look(Command::Sharp).isChecked);
}

void changesTheColors() {
    const Clip start = recorded(3);
    EditorModel model(start);
    for (int i = 1; i <= 30; ++i) {  // a slider
        model.set(Setting::Contrast, i);
    }
    model.settle();
    model.set(Setting::Contrast, 40);
    model.set(Setting::Brightness, -5);
    model.run(Command::Undo, Now);
    CHECK(model.clip().view.colors.contrast == 40 && model.clip().view.colors.brightness == 0);
    model.run(Command::Undo, Now);
    CHECK(model.clip().view.colors.contrast == 30);
    model.set(Setting::Hue, 500);
    CHECK(model.value(Setting::Hue) == 180 && isOn(model, Command::ResetPicture));
    model.run(Command::ResetPicture, Now);
    CHECK(model.clip() == start && !isOn(model, Command::ResetPicture));

    CHECK(model.isOn(Setting::MostColors) && model.isOn(Setting::Saturation) && model.isOn(Setting::Hue) && model.isOn(Setting::DitheringAmount));
    model.set(Setting::Colors, static_cast<int>(ColorMode::Monochrome));
    CHECK(!model.isOn(Setting::MostColors) && !model.isOn(Setting::Saturation) && !model.isOn(Setting::Hue));
    model.set(Setting::MostColors, 8);
    CHECK(model.clip().view.colors.most == 256);
    model.set(Setting::Dithering, static_cast<int>(Dithering::None));
    CHECK(!model.isOn(Setting::DitheringAmount));
    model.set(Setting::Colors, 99);
    CHECK(model.clip().view.colors.isPossible());
    model.set(Setting::Repeats, 3);
    CHECK(model.clip().repeats == 3);
}

void cutsCopiesAndPastes() {
    EditorModel model(recorded(5));
    CHECK(!isOn(model, Command::Paste));
    model.choose({{.first = 1}, {.first = 3}}, 1);
    model.run(Command::Cut, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 3, 5}) && isSelected(model, 1, 1));
    model.select(2);
    model.run(Command::Paste, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 3, 5, 2, 4}) && isSelected(model, 3, 2) && model.current() == 3);
    CHECK(model.clip().frames[4].delay == Hundredths{5});
    model.run(Command::Duplicate, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 3, 5, 2, 4, 2, 4}) && isSelected(model, 5, 2));
    model.run(Command::Undo, Now);
    CHECK(isSelected(model, 3, 2));
    model.run(Command::Undo, Now);
    model.run(Command::Undo, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 2, 3, 4, 5}) && model.selection().size() == 2 && !model.hasUnsavedChanges());
    model.select(0);
    model.run(Command::Copy, Now);
    CHECK(!isOn(model, Command::Undo) && isOn(model, Command::Paste));
    model.run(Command::SelectAll, Now);
    CHECK(!isOn(model, Command::Cut) && isOn(model, Command::Copy));

    // What was hidden must not come back with a frame that was copied before.
    model.choose(Tool::Fill);
    model.beginStroke({0, 0});
    model.moveStroke({30, 30});
    model.endStroke(true);
    CHECK(!isOn(model, Command::Paste));
}

void deletesOnOneSide() {
    EditorModel model(recorded(6));
    CHECK(!isOn(model, Command::DeleteBefore) && isOn(model, Command::DeleteAfter));
    model.select(2);
    model.select(3, true);
    model.run(Command::DeleteBefore, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{3, 4, 5, 6}) && isSelected(model, 0, 2) && model.current() == 1);
    model.run(Command::DeleteAfter, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{3, 4}) && isSelected(model, 0, 2) && !isOn(model, Command::DeleteAfter));
    model.run(Command::Undo, Now);
    model.run(Command::Undo, Now);
    CHECK(isSelected(model, 2, 2) && model.clip().frames.size() == 6);
}

void reverses() {
    EditorModel model(recorded(5));
    CHECK(model.look(Command::Reverse).name == L"Reverse all frames");
    model.run(Command::Reverse, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{5, 4, 3, 2, 1}));
    model.run(Command::Undo, Now);
    model.choose({{.first = 0}, {.first = 2, .count = 2}}, 0);
    CHECK(model.look(Command::Reverse).name == L"Reverse these frames");
    model.run(Command::Reverse, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{4, 2, 3, 1, 5}));
    model.run(Command::Undo, Now);
    model.select(1);
    model.select(3, true);
    model.run(Command::AddReversed, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 2, 3, 4, 3, 2, 5}) && isSelected(model, 4, 2));
    model.run(Command::Undo, Now);
    model.select(1);
    model.run(Command::AddReversed, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 2, 3, 4, 5, 4, 3, 2, 1}));
}

void deletesWhatDoesNotMove() {
    Clip start = recorded(3);
    start.frames.insert(start.frames.begin() + 1, 2, start.frames[0]);  // 1, 1, 1, 2, 3
    EditorModel model(start);
    model.select(2);
    model.run(Command::DeleteUnchanged, Now);
    CHECK((colorsOf(model) == std::vector<Rgb>{1, 2, 3}) && model.clip().length() == start.length() && isSelected(model, 0, 1));
    model.run(Command::DeleteUnchanged, Now);  // nothing to do, so no step
    model.run(Command::Undo, Now);
    CHECK(model.clip() == start && model.current() == 2);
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
    model.choose(Tool::Freeze);
    CHECK(model.look(Tool::Freeze).name == L"Freeze part of the picture" && !model.isForAll());
    model.set(Setting::Brush, 10);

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
    model.run(Command::Undo, Now);
    CHECK(colorOf(model, 1, 30, 20) == 2 && !isOn(model, Command::Undo) && model.tool() == Tool::Freeze);

    // The one that shows, in the frames that are chosen.
    CHECK(model.value(Setting::KeptPicture) == static_cast<int>(KeptPicture::Before) && model.current() == 2);
    model.set(Setting::KeptPicture, static_cast<int>(KeptPicture::Shown));
    model.beginStroke({30, 20});
    model.endStroke(true);
    CHECK(colorOf(model, 0, 30, 20) == 1 && colorOf(model, 1, 30, 20) == 3 && colorOf(model, 2, 30, 20) == 3 && colorOf(model, 3, 30, 20) == 4);
}

void playsWithAnyTool() {
    EditorModel model(recorded(4));
    model.choose(Tool::Freeze);
    model.run(Command::Play, Now);
    CHECK(model.isPlaying());
    model.beginStroke({5, 5});  // nobody can paint on something that moves
    CHECK(!model.isPlaying() && model.isDragging());
    model.run(Command::Delete, Now);
    CHECK(!model.isDragging());
}

// Six frames of a color each. Under the blur they are the same, so they can become one.
void blursAPlaceInAllFrames() {
    const Clip start = recorded(6);
    EditorModel model(start);
    const Area whole = start.store->area();
    model.select(4);
    model.choose(Tool::Blur);
    CHECK(model.isPainting() && model.isForAll() && model.look(Tool::Blur).isChecked);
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
    model.run(Command::Undo, Now);
    model.run(Command::Undo, Now);
    CHECK(model.clip() == start && model.current() == 4 && !model.hasUnsavedChanges());
}

void fillsAPlaceWithAColor() {
    EditorModel model(recorded(4));
    model.choose(Tool::Fill);
    model.set(Setting::Color, 0x123456);
    model.beginStroke({20, 10});
    model.moveStroke({40, 30});
    model.endStroke(true);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(colorOf(model, i, 30, 20) == 0x123456 && colorOf(model, i, 60, 20) == i + 1);
    }
    CHECK(model.clip().hides);
}

// One frame is all of them until somebody says otherwise, and several are only those.
void paintsWhereItIsMeant() {
    EditorModel model(recorded(5));
    const auto fill = [&](Rgb color) {
        model.set(Setting::Color, static_cast<std::int32_t>(color));
        model.beginStroke({0, 0});
        model.moveStroke({5000, 5000});
        model.endStroke(true);
        const auto colors = colorsOf(model);
        return static_cast<std::size_t>(std::ranges::count(colors, color));
    };
    CHECK(!isOn(model, Command::OnlyChosen));
    model.choose(Tool::Fill);
    model.select(2);
    CHECK(isOn(model, Command::OnlyChosen) && !model.look(Command::OnlyChosen).isChecked);
    CHECK(model.look(Command::OnlyChosen).name == L"Only in this frame");
    model.run(Command::OnlyChosen, Now);
    CHECK(model.look(Command::OnlyChosen).isChecked && fill(100) == 1);
    model.run(Command::NextFrame, Now);  // that stays so for the next ones
    CHECK(!model.isForAll() && fill(101) == 1);
    model.select(1, true);
    CHECK(!model.isForAll() && model.look(Command::OnlyChosen).name == L"Only in the 3 chosen frames");
    model.run(Command::OnlyChosen, Now);
    CHECK(model.isForAll() && fill(102) == 1 && model.clip().frames.size() == 1);
    EditorModel other(recorded(5));
    other.choose(Tool::Blur);
    other.run(Command::OnlyChosen, Now);
    other.choose(Tool::Freeze);  // and begins anew with another tool
    CHECK(other.isForAll());
}

// Three chosen frames become one. They are still what was meant, and not the whole GIF.
void blursOnlyTheChosenFrames() {
    const Clip start = recorded(6);
    EditorModel model(start);
    model.select(1);
    model.select(3, true);
    model.choose(Tool::Blur);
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
    CHECK(model.clip().hides && model.clip().length() == start.length());
    model.choose(Tool::Select);
    model.choose(Tool::Blur);  // which begins with one chosen frame, as anywhere else
    CHECK(model.isForAll());
    model.run(Command::Undo, Now);
    model.run(Command::Undo, Now);
    CHECK(model.clip() == start && !model.clip().hides && isSelected(model, 1, 3));

    model.select(2);  // from now on somebody means one frame, and so all of them
    CHECK(model.isForAll());
    EditorModel single(recorded(1));
    CHECK(single.look(Tool::Blur).isOn && !single.look(Tool::Freeze).isOn);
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
    model.choose(Tool::Blur);
    for (int i = 0; i < 2; ++i) {
        model.beginStroke({0, 0});
        model.moveStroke({5000, 5000});
        CHECK(throws<std::system_error>([&] { model.endStroke(true, 1); }));
        CHECK(model.clip() == start && !model.clip().hides && !model.isDragging() && !isOn(model, Command::Undo));
    }
    CHECK(!model.hasUnsavedChanges());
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
    model.set(Setting::Brush, 10);
    model.choose(Tool::Freeze);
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
    model.run(Command::SelectAll, Now);
    paintAt(model, 100);
    CHECK(colorsAt(model, 100) == std::vector<Rgb>({1, 1, 1, 1}));
    while (isOn(model, Command::Undo)) {
        model.run(Command::Undo, Now);
    }
    CHECK(!model.hasUnsavedChanges() && model.tool() == Tool::Freeze);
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
    for (const Command off : {Command::Cut, Command::Delete, Command::DeleteEveryOther, Command::DeleteUnchanged, Command::DeleteBefore,
                              Command::DeleteAfter, Command::Reverse, Command::AddReversed, Command::PlayBackAndForth, Command::Play,
                              Command::NextFrame, Command::PreviousFrame, Command::FirstFrame, Command::LastFrame, Command::ShowChanges,
                              Command::Undo, Command::Redo, Command::Paste}) {
        CHECK(!isOn(model, off));
        model.run(off, Now);
    }
    model.choose(Tool::Freeze);
    CHECK(model.tool() == Tool::Select);
    model.set(Setting::Speed, 50);
    model.set(Setting::Rate, 5);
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
            switch (below(14)) {
                case 0: model.select(static_cast<std::size_t>(below(14)), below(2) == 0); break;
                case 1: model.set(Setting::Delay, below(100)); break;
                case 2: model.dragTrim(below(2) == 0 ? TrimEnd::Start : TrimEnd::End, static_cast<std::size_t>(below(14))); break;
                case 3: model.endTrim(below(4) != 0); break;
                case 4: model.dragCrop(model.cropFrame(), static_cast<CropGrip>(below(9)), below(60) - 30, below(60) - 30); break;
                case 5:
                    model.beginStroke({static_cast<double>(below(140)), static_cast<double>(below(90))});
                    model.moveStroke({static_cast<double>(below(140)), static_cast<double>(below(90))});
                    break;
                case 6: model.endStroke(below(4) != 0, static_cast<std::uint64_t>(i)); break;
                case 7: (void)model.play(time); break;
                case 9: model.nudge(Setting::Delay, below(5) - 2); break;
                case 8:
                    model.choose({{.first = static_cast<std::size_t>(below(14)), .count = static_cast<std::size_t>(below(3))},
                                  {.first = static_cast<std::size_t>(below(14))}},
                                 static_cast<std::size_t>(below(14)));
                    break;
                case 10: model.choose(static_cast<Tool>(below(static_cast<int>(Tool::Fill) + 1))); break;
                case 11: model.set(static_cast<Setting>(below(static_cast<int>(Setting::KeptPicture) + 1)), below(250) - 20); break;
                default: model.run(static_cast<Command>(below(static_cast<int>(Command::Save) + 1)), time); break;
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
            CHECK(clip.frames.size() < 4000 && clip.view.colors.isPossible() && clip.view.isPossible({clip.view.width(), clip.view.height()}));
            CHECK(!model.cropFrame().empty() || model.tool() != Tool::Crop);
            CHECK(!clip.view.crop.empty() && clip.view.crop.right <= Width && clip.view.crop.bottom <= Height);
        }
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
    limitsTheFrameRate();
    playsAtTheRightTimes();
    playsWithAnyTool();
    trimsBothEnds();
    cutsCopiesAndPastes();
    deletesOnOneSide();
    reverses();
    deletesWhatDoesNotMove();
    crops();
    cropsWithWhateverComesNext();
    changesTheSize();
    changesTheColors();
    neverLosesTheCropFrame();
    freezesStrokeByStroke();
    blursAPlaceInAllFrames();
    fillsAPlaceWithAColor();
    paintsWhereItIsMeant();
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
