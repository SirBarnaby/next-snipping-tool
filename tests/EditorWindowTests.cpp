// The editor's real window with Windows' own controls. It never reaches the screen, and no key or
// mouse is used. What a person does comes the way Narrator does it, or through the function that
// gets the keys.

#include "Check.h"
#include "EditorSamples.h"
#include "KeysAndPresses.h"
#include "Narrator.h"
#include "OnWindows.h"
#include "recorder/FrameRenderer.h"
#include "recorder/editor/window/EditorWindow.h"
#include "win/Clock.h"
#include "win/Handle.h"

#include "../probes/LargeText.h"

#include <winrt/Windows.UI.Xaml.Automation.Provider.h>

#include <dbghelp.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <future>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::Image;
using snip::SaveFailure;
using winrt::Windows::System::VirtualKey;
using What = snip::link::Message::What;

namespace test = snip::test;

namespace {

// Frame i has the color i + 1. The pointer is in all of them.
Clip recordedFrames(std::uint32_t count, std::uint32_t width = 320, std::uint32_t height = 180) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(width, height);
    const auto pointer = whiteSquare(4);
    for (std::uint32_t i = 0; i < count; ++i) {
        clip.frames.push_back(
            {.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(width, height, i + 1))),
             .pointer = {.shape = pointer, .left = 300, .top = 170},
             .delay = Hundredths{4}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = width, .bottom = height};
    return clip;
}

struct Editor {
    explicit Editor(const Clip& clip, int textPercent = 0, const std::wstring& place = L"D:\\Work\\Recording 1.gif")
        : window({.recording = {.clip = clip, .gifBytes = 1'468'006, .number = 42, .saved = {.place = place, .stamp = 1}},
                  .newFile = [this] { return std::make_shared<Files::File>(files, ++files->made); },
                  .doors = {.choosePlace = [this](HWND, const std::wstring&) { return chosen; },
                            .saveFrame =
                                [this](HWND, const std::wstring&, std::size_t frame, const Image& picture) {
                                    savedFrame = frame;
                                    savedColor = colorAt(picture, 0);
                                    return chosen;
                                },
                            .copyWords = [this](const std::wstring& words) { copiedWords = words; }},
                  .unseen = true,
                  .textPercent = textPercent},
                 app) {
        window.window().show();
        // The first picture can be there before the window has any size.
        CHECK(until([this] {
            return window.picture().shown() != nullptr && content().IsLoaded() && content().ActualWidth() > 0 && window.picture().percent() > 0;
        }));
    }

    // Lets the window go on until something holds. False if it doesn't in time, or the window has
    // been closed.
    bool until(const std::function<bool()>& holds, std::chrono::milliseconds longest = 60s) {
        return test::waitFor(holds, [this] { return window.step(10); }, static_cast<DWORD>(longest.count()));
    }
    bool asNarrator(const std::function<bool(const Reader&)>& act) {
        return test::asNarrator(window.window().window(), [this](const auto& holds) { until(holds, 200s); }, act);
    }
    bool shows(Rgb color) {
        return until([&] { return colorAt(*window.picture().shown(), 0) == color; });
    }
    bool hear(What what, SaveFailure why = {}) {
        return window.hear({.what = what, .recording = 42, .why = why, .saved = {.place = L"D:\\Work\\Recording 1.gif", .stamp = 2}});
    }
    EditorModel& model() { return window.model(); }
    xaml::FrameworkElement content() { return window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>(); }
    // Types into a box, as if it had been typed.
    void type(const wchar_t* box, Setting setting, const wchar_t* words) {
        part<xaml::Controls::TextBox>(content(), box).Text(words);
        CHECK(window.boxes().press(setting, VirtualKey::Enter));
    }
    std::wstring wordsIn(const wchar_t* name) { return std::wstring(part<xaml::Controls::TextBlock>(content(), name).Text()); }
    void use(Tool tool) { window.toolOptions().choose(tool); }

    // What the person chooses, and what became of it.
    std::optional<std::wstring> chosen;
    std::optional<std::size_t> savedFrame;
    Rgb savedColor = 0;
    std::wstring copiedWords;
    std::shared_ptr<Files::Kept> files = std::make_shared<Files::Kept>();
    FakeApp app;
    EditorWindow window;
};

bool isSelected(Editor& editor, const std::vector<FrameRange>& frames) { return editor.model().selection() == frames; }

// ---- Tests ----

void tellsNarratorWhatThereIs() {
    Editor editor(recordedFrames(8));
    CHECK(editor.shows(1));
    CHECK(editor.until([&] { return editor.window.strip().picturesShown() == 8; }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        for (const wchar_t* const name :
             {L"Undo", L"Redo", L"Cut", L"Copy", L"Paste after", L"Duplicate", L"Delete frame", L"Delete every other frame", L"Reverse all frames",
              L"Play back and forth", L"Show changes", L"Show pointer", L"Copy GIF", L"Save as", L"Save", L"Choose", L"Move the picture", L"Zoom",
              L"Pick a color", L"Crop", L"Freeze part of the picture", L"Blur part of the picture", L"Fill part of the picture with a color",
              L"First frame", L"Previous frame", L"Play", L"Next frame", L"Last frame", L"Longer", L"Shorter", L"Choose all", L"Keep the proportions",
              L"Time", L"Size", L"Colors", L"Picture", L"Reset the picture", L"Zoom, 100%"}) {
            if (!reader.has(name, UIA_ButtonControlTypeId)) {
                std::fprintf(stderr, "no button %ls\n", name);
                CHECK(false);
            }
        }
        CHECK(!reader.isOn(L"Undo") && !reader.isOn(L"Previous frame") && reader.isOn(L"Play"));
        CHECK(reader.hasNo(L"Cancel", UIA_ButtonControlTypeId) && reader.hasNo(L"Close", UIA_ButtonControlTypeId));
        for (const wchar_t* const name : {L"Frame rate", L"Speed", L"Repeat", L"Width", L"Height", L"Scale", L"Number of colors", L"Brightness"}) {
            CHECK(reader.has(name, UIA_EditControlTypeId));
        }
        CHECK(reader.has(L"Color mode", UIA_ComboBoxControlTypeId) && reader.has(L"Dithering", UIA_ComboBoxControlTypeId));
        CHECK(reader.has(L"Number of colors", UIA_SliderControlTypeId) && reader.has(L"Sharp pixels", UIA_CheckBoxControlTypeId));
        CHECK(reader.has(L"Frames", UIA_ListControlTypeId) && reader.has(L"Shown for (seconds)", UIA_EditControlTypeId));
        CHECK(reader.has(L"Frame 1 of 8, 0.04 seconds", UIA_ListItemControlTypeId));
        CHECK(reader.has(L"Frame 1 of 8, 0.04 seconds", UIA_ImageControlTypeId));
        CHECK(reader.has(L"Start of GIF", UIA_ThumbControlTypeId) && reader.has(L"End of GIF", UIA_ThumbControlTypeId));
        CHECK(reader.has(L"Finished GIF, 320 by 180 pixels, 8 frames, 0.32 seconds, 1.4 MB", UIA_GroupControlTypeId));
        return true;
    }));
}

void editsWithNarrator() {
    Editor editor(recordedFrames(8));
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.choose(L"Frame 3 of 8, 0.04 seconds"); }));
    CHECK(editor.shows(3) && isSelected(editor, {{.first = 2}}));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.choose(L"Frame 6 of 8, 0.04 seconds", true) && reader.choose(L"Frame 7 of 8, 0.04 seconds", true);
    }));
    CHECK(editor.shows(7) && isSelected(editor, {{.first = 2}, {.first = 5, .count = 2}}));
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.press(L"Delete 3 frames"); }));
    CHECK(editor.shows(4) && editor.model().clip().frames.size() == 5 && isSelected(editor, {{.first = 2}}));
    CHECK(editor.until([&] { return editor.window.strip().picturesShown() == 5; }));

    CHECK(editor.asNarrator([](const Reader& reader) {
        CHECK(reader.has(L"Frame 5 of 5, 0.04 seconds", UIA_ListItemControlTypeId));
        return reader.press(L"Undo");
    }));
    CHECK(editor.model().clip().frames.size() == 8 && isSelected(editor, {{.first = 2}, {.first = 5, .count = 2}}));

    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Show pointer"); }));
    CHECK(!editor.model().clip().view.showsPointer);
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Show changes"); }));
    CHECK(editor.model().look(Command::ShowChanges).isChecked && !editor.model().look(Command::ShowPointer).isChecked);
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Show changes"); }));

    CHECK(editor.asNarrator([](const Reader& reader) {
        // From one that isn't chosen yet, since the others wouldn't be let go otherwise.
        return reader.choose(L"Frame 1 of 8, 0.04 seconds") && reader.choose(L"Frame 3 of 8, 0.04 seconds") && reader.write(L"Shown for (seconds)", L"0,5") && reader.press(L"Longer") && reader.press(L"Next frame");
    }));
    CHECK(editor.model().clip().frames[2].delay == Hundredths{51} && editor.model().current() == 3);
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Frame 3 of 8, 0.51 seconds", UIA_ListItemControlTypeId) &&
               reader.write(L"Shown for (seconds)", L"long") && reader.press(L"Previous frame");
    }));
    CHECK(editor.model().clip().frames[3].delay == Hundredths{4});  // that was no time
}

void changesTheSize() {
    Editor editor(recordedFrames(3));
    const auto width = part<xaml::Controls::TextBox>(editor.content(), L"Width");
    CHECK(width.Text() == L"320" && editor.wordsIn(L"PixelsOfGif") == L"320 x 180");
    editor.type(L"Scale", Setting::Scale, L"50");
    CHECK(editor.model().clip().view.percent() == 50 && width.Text() == L"160");
    CHECK(part<xaml::Controls::TextBox>(editor.content(), L"Scale").Text() == L"50%");
    CHECK(editor.until([&] { return editor.window.picture().shown()->width() == 160; }));
    editor.type(L"Width", Setting::Width, L"80");
    CHECK(editor.model().clip().view.height() == 45 && editor.wordsIn(L"PixelsOfGif") == L"80 x 45");
    editor.window.run(Command::KeepShape);
    editor.type(L"Height", Setting::Height, L"90 pixels");
    CHECK(editor.model().clip().view.width() == 80 && editor.model().clip().view.height() == 90);
    editor.type(L"Height", Setting::Height, L"none");
    CHECK(part<xaml::Controls::TextBox>(editor.content(), L"Height").Text() == L"90");
}

void playsFasterAndSlower() {
    Clip clip = recordedFrames(4);
    clip.frames[1].delay = clip.frames[2].delay = Hundredths{2};
    Editor editor(clip);
    CHECK(editor.wordsIn(L"TimeOfAll") == L"0.12 s in all" && editor.wordsIn(L"TimeOfEach").empty());
    editor.type(L"Speed", Setting::Speed, L"200");
    CHECK(editor.model().clip().frames.size() == 3 && editor.model().clip().length() == Hundredths{6});
    CHECK(editor.wordsIn(L"TimeOfAll") == L"0.06 s in all" && editor.wordsIn(L"TimeOfEach") == L"0.02 s each");
    CHECK(editor.window.press(VirtualKey::Z, true, false) && editor.model().clip().frames.size() == 4);
    CHECK(editor.window.boxes().press(Setting::Speed, VirtualKey::Up) && editor.model().clip().speed == 105);
}

// A slider that is dragged is one step, and a list is one too.
void changesTheColors() {
    Editor editor(recordedFrames(3));
    const auto most = part<xaml::Controls::Slider>(editor.content(), L"MostColorsSlider");
    for (const double colors : {200.0, 100.0, 16.0}) {
        most.Value(colors);
    }
    CHECK(editor.model().value(Setting::MostColors) == 16 && editor.wordsIn(L"ColorsOfGif") == L"16 colors");
    CHECK(part<xaml::Controls::TextBox>(editor.content(), L"MostColors").Text() == L"16");
    editor.model().settle();
    part<xaml::Controls::ComboBox>(editor.content(), L"Colors").SelectedIndex(static_cast<int>(ColorMode::Monochrome));
    CHECK(editor.model().value(Setting::Colors) == static_cast<int>(ColorMode::Monochrome) && !most.IsEnabled());
    CHECK(editor.wordsIn(L"ColorsOfGif") == L"2 colors" && editor.shows(0));  // the window shows it as the GIF will
    CHECK(editor.window.press(VirtualKey::Z, true, false) && most.IsEnabled() && most.Value() == 16);
    CHECK(editor.window.press(VirtualKey::Z, true, false) && most.Value() == 256 && !editor.model().look(Command::Undo).isOn);
    CHECK(editor.shows(1));
}

void zooms() {
    Editor editor(recordedFrames(3));
    const auto picture = part<xaml::FrameworkElement>(editor.content(), L"Shown");
    const auto percent = [&] { return AutomationProperties::GetName(part<xaml::Controls::Button>(editor.content(), L"ZoomPercent")); };
    CHECK(editor.window.picture().percent() == 100 && !editor.window.picture().move(10, 10));  // all of it is in view
    CHECK(editor.window.press(VirtualKey::Add, true, false) && editor.window.picture().percent() == 200 && percent() == L"Zoom, 200%");
    CHECK(editor.window.press(VirtualKey::Add, true, false) && editor.window.press(VirtualKey::Add, true, false) && percent() == L"Zoom, 400%");
    CHECK(editor.until([&] { return picture.Width() < 320 * 4; }));  // only what is in view gets that large
    editor.use(Tool::Hand);
    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.model().current() == 0);
    CHECK(editor.window.press(VirtualKey::Number0, true, false) && percent() == L"Zoom, 100%" && editor.window.picture().zoom().percent == Zoom::Fit);
}

xaml::Controls::MenuFlyoutItem itemOf(const xaml::Controls::MenuFlyout& menu, const wchar_t* words) {
    for (const auto& each : menu.Items()) {
        if (const auto item = each.try_as<xaml::Controls::MenuFlyoutItem>(); item && item.Text() == words) {
            return item;
        }
    }
    std::fprintf(stderr, "the menu has no %ls\n", words);
    return nullptr;
}

void press(const xaml::UIElement& button) {
    using namespace xaml::Automation;
    Peers::FrameworkElementAutomationPeer::CreatePeerForElement(button).as<Provider::IInvokeProvider>().Invoke();
}

void knowsTheMenu() {
    Editor editor(recordedFrames(6));
    editor.model().choose({{.first = 1, .count = 2}}, 1);
    editor.window.menu().open(editor.content(), {40, 40});
    const auto find = [&](const wchar_t* words) { return itemOf(editor.window.menu().menu(), words); };
    CHECK(find(L"Cut").KeyboardAcceleratorTextOverride() == L"Ctrl+X" && !find(L"Paste after").IsEnabled());
    CHECK(find(L"Reverse these frames") && find(L"Delete every other frame") && find(L"Choose all"));
    press(find(L"Delete all after"));
    CHECK(editor.until([&] { return editor.model().clip().frames.size() == 3; }));
    editor.chosen = L"D:\\Work\\One.png";
    press(find(L"Save this frame as a picture"));
    CHECK(editor.until([&] { return editor.savedFrame.has_value(); }) && editor.savedFrame == 1 && editor.savedColor == 2);
    CHECK(editor.until([&] { return editor.wordsIn(L"ProgressWords") == L"Saved to Work"; }));
}

// Without a file Save asks for one, as Save as always does.
void asksWhereToSave() {
    Editor editor(recordedFrames(4), 0, {});
    editor.window.run(Command::Save);
    CHECK(editor.app.sent.empty() && !editor.window.life().isBusy());  // the person thought better of it
    editor.chosen = L"D:\\Work\\Mine.gif";
    editor.window.run(Command::Save);
    CHECK(editor.until([&] { return editor.app.sent.size() == 1; }) && editor.app.sent[0].target == editor.chosen);
}

void knowsTheKeys() {
    Editor editor(recordedFrames(8));
    const auto press = [&](VirtualKey key, bool ctrl = false, bool shift = false) { return editor.window.press(key, ctrl, shift); };
    CHECK(press(VirtualKey::Right) && press(VirtualKey::Right) && press(VirtualKey::Right, false, true));
    CHECK(isSelected(editor, {{.first = 2, .count = 2}}) && editor.model().current() == 3 && editor.shows(4));
    CHECK(press(VirtualKey::Left) && isSelected(editor, {{.first = 2}}));
    CHECK(press(VirtualKey::Delete) && editor.model().clip().frames.size() == 7);
    CHECK(press(VirtualKey::Z, true) && editor.model().clip().frames.size() == 8);
    CHECK(press(VirtualKey::Y, true) && editor.model().clip().frames.size() == 7);
    CHECK(press(VirtualKey::Z, true) && press(VirtualKey::Z, true, true) && editor.model().clip().frames.size() == 7);
    CHECK(press(VirtualKey::End) && editor.model().current() == 6 && press(VirtualKey::Right) && editor.model().current() == 6);
    CHECK(press(VirtualKey::Home) && press(VirtualKey::Left) && editor.model().current() == 0);
    CHECK(press(VirtualKey::A, true) && isSelected(editor, {{.first = 0, .count = 7}}));
    CHECK(press(VirtualKey::Space) && editor.model().isPlaying() && press(VirtualKey::Space) && !editor.model().isPlaying());
    CHECK(!press(VirtualKey::Escape) && !press(VirtualKey::Enter) && !press(VirtualKey::F1) && !press(VirtualKey::P, true));
    CHECK(press(VirtualKey::F) && editor.model().tool() == Tool::Freeze && press(VirtualKey::Escape) && editor.model().tool() == Tool::Select);
    CHECK(press(VirtualKey::Home) && press(VirtualKey::X, true) && press(VirtualKey::V, true) && editor.model().clip().frames.size() == 7);
    CHECK(editor.model().current() == 1 && press(VirtualKey::D, true) && editor.model().clip().frames.size() == 8);
    CHECK(press(VirtualKey::Back, true) && editor.model().clip().frames.size() == 6);
    CHECK(press(VirtualKey::S, true) && editor.until([&] { return editor.app.sent.size() == 1; }));
    CHECK(editor.app.sent[0].what == What::SaveGif);
    CHECK(press(VirtualKey::S, true) && press(VirtualKey::C, true));  // it is on its way already
    editor.hear(What::GifSaved);
    CHECK(editor.until([&] { return editor.app.sent.size() == 2; }) && editor.app.sent[1].what == What::CopyGif);
}

void saysWhatHappens() {
    Editor editor(recordedFrames(6));
    editor.app.takes = false;
    CHECK(editor.asNarrator([](const Reader& reader) {
        const auto press = [&](const wchar_t* button) { return [&reader, button] { return reader.press(button); }; };
        CHECK(reader.hearsAfter(L"Frame 2 of 6, 0.04 seconds", press(L"Next frame")));
        CHECK(reader.hearsAfter(L"Frame 2 of 5, 0.04 seconds", press(L"Delete frame")));
        CHECK(reader.hearsAfter(L"Crop area, 320 by 180 pixels, 0 from the left, 0 from the top", [&] { return reader.toggle(L"Crop"); }));
        CHECK(reader.press(L"Cancel"));
        CHECK(reader.hearsAllAfter({L"Finishing the GIF", L"Couldn't save the changes.\nTry again."}, press(L"Save")));
        return true;
    }));
    editor.app.takes = true;
    CHECK(editor.asNarrator([&](const Reader& reader) {
        // The app's answer only counts once it was asked, so it says that again and again.
        const std::jthread app([&editor](const std::stop_token& stop) {
            while (!stop.stop_requested()) {
                std::this_thread::sleep_for(20ms);
                editor.hear(What::GifCopied);
            }
        });
        return reader.hearsAfter(L"Copied", [&] { return reader.press(L"Copy GIF"); });
    }));
}

// With the pointer, as the picture hears it. The window shows it as it would then.
void dragMark(Editor& editor, float x, float y, float toX, float toY, bool counts = true) {
    editor.model().pressMarks({.x = x, .y = y}, 1, 6, false);
    editor.model().marks().hand().move({.x = toX, .y = toY}, false);
    editor.window.picture().refresh();
    if (counts) {
        editor.model().marks().hand().release(true);
        editor.window.picture().refresh();
    }
}

std::uint32_t shownInLayer(Editor& editor) {
    const auto layer = part<xaml::Controls::Canvas>(editor.content(), L"Marks");
    return layer.Children().GetAt(0).as<xaml::Controls::Canvas>().Children().Size();
}

bool hasColor(Editor& editor, Rgb color, std::uint32_t x, std::uint32_t y) {
    return editor.until([&] { return colorAt(*editor.window.picture().shown(), x, y) == color; });
}

void drawsOnThePicture() {
    constexpr Rgb Red = 0xE81123;
    Editor editor(recordedFrames(4));
    EditorModel& model = editor.model();
    const auto shows = [&](const wchar_t* group) { return part<xaml::UIElement>(editor.content(), group).Visibility() == xaml::Visibility::Visible; };
    const auto key = [&](VirtualKey which, bool ctrl = false, bool shift = false) { return editor.window.press(which, ctrl, shift); };
    editor.window.picture().focus();
    CHECK(key(VirtualKey::R) && model.tool() == Tool::Box && shows(L"ColorOptions") && shows(L"GroundOptions") && shows(L"ThicknessOptions"));
    CHECK(shows(L"CornerOptions") && !shows(L"TextSizeOptions") && !shows(L"BrushOptions") && editor.wordsIn(L"ToolWords") == L"Box");
    dragMark(editor, 50, 40, 150, 100, false);
    CHECK(shownInLayer(editor) == 1 && model.clip().marks.empty());
    model.marks().hand().release(true);
    editor.window.picture().refresh();
    CHECK(shownInLayer(editor) == 1 || colorAt(*editor.window.picture().shown(), 50, 70) == Red);  // it is never in neither of them
    CHECK(hasColor(editor, Red, 50, 70) && colorAt(*editor.window.picture().shown(), 100, 70) == 1);
    CHECK(editor.until([&] { return shownInLayer(editor) == 0; }));
    CHECK(editor.window.picture().name() == L"Box, 50 from the left, 40 from the top");

    // The keys are for it, and not for the frames.
    CHECK(key(VirtualKey::Right) && key(VirtualKey::Down, false, true) && model.current() == 0);
    CHECK(editor.window.picture().name() == L"Box, 51 from the left, 50 from the top");
    editor.type(L"Thickness", Setting::Thickness, L"10");
    CHECK(model.clip().marks[0].mark.style.width == 10 && hasColor(editor, Red, 55, 80));
    editor.window.picture().focus();
    CHECK(key(VirtualKey::D, true) && model.clip().marks.size() == 2 && model.clip().frames.size() == 4);
    CHECK(key(VirtualKey::Delete) && model.clip().marks.size() == 1 && model.clip().frames.size() == 4);
    CHECK(key(VirtualKey::Delete) && model.clip().frames.size() == 3);  // now nothing else is chosen
    CHECK(key(VirtualKey::Z, true) && key(VirtualKey::V) && key(VirtualKey::Tab) && model.marks().hasChosen());
    CHECK(!key(VirtualKey::Tab) && !model.marks().hasChosen());  // and on to what comes after the picture
    CHECK(key(VirtualKey::Tab) && key(VirtualKey::Escape) && !model.marks().hasChosen() && model.tool() == Tool::Select);

    model.marks().hand().choose({1});
    editor.window.menu().openForMarks(editor.content(), {40, 40});
    const auto only = itemOf(editor.window.menu().menu(), L"Only in this frame");
    CHECK(itemOf(editor.window.menu().menu(), L"In all frames").as<xaml::Controls::ToggleMenuFlyoutItem>().IsChecked());
    CHECK(only && itemOf(editor.window.menu().menu(), L"Bring to front") && itemOf(editor.window.menu().menu(), L"Copy").KeyboardAcceleratorTextOverride() == L"Ctrl+C");
    editor.window.run(Command::ShowInChosen);
    CHECK(model.clip().framesWith(1) == std::vector{FrameRange{.first = 0}});
}

void writesOnThePicture() {
    Editor editor(recordedFrames(3));
    EditorModel& model = editor.model();
    const auto save = part<xaml::Controls::Button>(editor.content(), L"Save");
    editor.use(Tool::Words);
    CHECK(!save.IsEnabled());
    dragMark(editor, 60, 60, 60, 60);
    CHECK(editor.window.picture().layer().isWriting() && !editor.window.picture().hasWords() && model.clip().marks.empty());
    editor.window.picture().layer().type(L"Click here");
    CHECK(editor.until([&] { return save.IsEnabled(); }));
    editor.type(L"TextSize", Setting::TextSize, L"40");  // it goes on meanwhile
    CHECK(editor.window.picture().layer().isWriting());
    // With F6 or a right click the picture gets the keys and not the box, and they do nothing else meanwhile.
    const auto picture = part<xaml::Controls::Border>(editor.content(), L"PicturePlace").Child().as<xaml::Controls::Control>();
    CHECK(editor.until([&] { return picture.Focus(xaml::FocusState::Programmatic) && picture.FocusState() != xaml::FocusState::Unfocused; }));
    for (const VirtualKey each : {VirtualKey::Delete, VirtualKey::Right, VirtualKey::Enter}) {
        CHECK(editor.window.press(each, false, false));
    }
    CHECK(!editor.window.press(VirtualKey::Tab, false, false));  // on to what comes after the picture
    CHECK(editor.window.picture().layer().isWriting() && model.current() == 0 && model.clip().frames.size() == 3);
    editor.window.run(Command::NextFrame);  // whatever else is done, the words stay
    CHECK(!editor.window.picture().layer().isWriting() && model.clip().marks.size() == 1 && model.current() == 1);
    const snip::marks::Mark& mark = model.clip().marks.at(0).mark;
    const auto& words = std::get<snip::marks::Words>(mark.what);
    CHECK(words.text == L"Click here" && mark.style.width == 40 && words.taken.width > 100 && words.taken.height > 40);
    CHECK(editor.until([&] {
        const Image& shown = *editor.window.picture().shown();
        int painted = 0;
        for (std::uint32_t x = 60; x < 250; ++x) {
            for (std::uint32_t y = 40; y < 120; ++y) {
                painted += colorAt(shown, x, y) == 0xE81123 ? 1 : 0;
            }
        }
        return painted > 200;
    }));
}

void choosesColors() {
    Editor editor(recordedFrames(3));
    EditorModel& model = editor.model();
    editor.use(Tool::Arrow);
    snip::editing::ColorBox& color = editor.window.toolOptions().color();
    color.open();
    CHECK(editor.until([&] { return color.choices().IsOpen(); }));
    const auto rows = color.choices().Content().as<xaml::Controls::StackPanel>().Children();
    CHECK(rows.Size() == 6);  // the last one takes it from the picture
    // Orange, in the second row.
    const auto orange = rows.GetAt(1).as<xaml::Controls::StackPanel>().Children().GetAt(2).as<xaml::Controls::Button>();
    CHECK(!AutomationProperties::GetName(orange).empty());
    press(orange);
    CHECK(editor.until([&] { return model.value(Setting::Color) == 0xFF5500; }));
    const auto box = part<xaml::Controls::TextBox>(editor.content(), L"Color");
    CHECK(box.Text() == L"#FF5500");
    dragMark(editor, 50, 40, 150, 40);
    CHECK(hasColor(editor, 0xFF5500, 100, 40));
    box.Text(L"0a0b0c");
    editor.window.toolOptions().settle();
    CHECK(box.Text() == L"#0A0B0C" && hasColor(editor, 0x0A0B0C, 100, 40));
    CHECK(editor.window.press(VirtualKey::Z, true, false) && box.Text() == L"#FF5500");
    editor.use(Tool::Box);
    const auto fill = part<xaml::Controls::TextBox>(editor.content(), L"Fill");
    CHECK(fill.Text() == L"None" && part<xaml::UIElement>(editor.content(), L"FillNone").Visibility() == xaml::Visibility::Visible);
    fill.Text(L"#123456");
    editor.window.toolOptions().settle();
    CHECK(model.value(Setting::Ground) == 0x123456);
    fill.Text(L"");
    editor.window.toolOptions().settle();
    CHECK(model.value(Setting::Ground) == NoColor && fill.Text() == L"None");
}

// What shows but isn't confirmed yet must not get lost.
void savesWhatWasBegun() {
    Editor editor(recordedFrames(10));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return SUCCEEDED(reader.find(L"Frame 1 of 10, 0.04 seconds", UIA_ListItemControlTypeId)->SetFocus());
    }));
    CHECK(editor.until([&] { return editor.window.strip().isAtFrame(); }) && editor.window.strip().moveFocus(true));
    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.model().isTrimming());
    CHECK(editor.window.press(VirtualKey::S, true, false) && editor.model().clip().frames.size() == 9);
    CHECK(editor.until([&] { return editor.app.sent.size() == 1; }));
    editor.hear(What::GifSaved);
    CHECK(editor.until([&] { return !editor.model().hasUnsavedChanges(); }));

    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.model().isTrimming());
    editor.window.run(Command::Undo);  // takes back the trim that shows, and not the one before it
    CHECK(!editor.model().isTrimming() && editor.model().clip().frames.size() == 9 && !editor.model().hasUnsavedChanges());

    editor.use(Tool::Crop);
    editor.window.picture().focus();
    CHECK(editor.window.press(VirtualKey::Left, false, true));
    editor.window.close();
    CHECK(editor.window.life().isAsking() && editor.model().clip().view.crop.width() == 319);
}

void fitsWhateverTheSize() {
    Editor editor(recordedFrames(12));
    const auto content = editor.window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto list = part<xaml::Controls::ListView>(content, L"Strip");
    const auto leftIn = [](const xaml::UIElement& element, const xaml::UIElement& whole) {
        return element.TransformToVisual(whole).TransformPoint({0, 0}).X;
    };
    CHECK(editor.until([&] { return list.ContainerFromIndex(3) != nullptr; }));
    const auto item = list.ContainerFromIndex(3).as<xaml::FrameworkElement>();
    CHECK(leftIn(item, list) == editor.window.strip().place().leftOf(3) && item.ActualWidth() == 74);
    CHECK(item.ActualHeight() == 117);
    editor.window.strip().fit(225);  // large text needs more room below the frames
    CHECK(editor.until([&] { return item.ActualHeight() == 177 && item.ActualWidth() == 112; }));

    const auto shows = [&](const wchar_t* name) {
        return part<xaml::UIElement>(content, name).Visibility() == xaml::Visibility::Visible;
    };
    CHECK(shows(L"ToolHelp") && shows(L"ReverseWords") && shows(L"PixelsOfGif"));
    editor.model().select(8);
    editor.window.press(VirtualKey::Right, false, false);  // the last frame that still fits
    const auto isInView = [&](std::size_t frame) {
        const StripPlace strip = editor.window.strip().place();
        return strip.leftOf(frame) >= 0 && strip.leftOf(frame + 1) <= strip.width;
    };
    CHECK(editor.until([&] { return isInView(9) && !isInView(10); }));
    const HWND window = editor.window.window().window();
    SetWindowPos(window, nullptr, 0, 0, MulDiv(640, static_cast<int>(GetDpiForWindow(window)), 96), 600,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    const auto size = part<xaml::FrameworkElement>(content, L"SizeOfGif");
    CHECK(editor.until([&] { return content.ActualWidth() < 640 && !shows(L"ReverseWords"); }));
    CHECK(editor.until([&] { return leftIn(size, content) + size.ActualWidth() <= content.ActualWidth(); }));
    CHECK(editor.until([&] { return isInView(9); }));
}

// The words in the window that aren't there as a whole.
std::vector<std::wstring> cutOffIn(const xaml::FrameworkElement& window) {
    using xaml::Media::VisualTreeHelper;
    constexpr double Rounding = 1;
    std::vector<std::wstring> found;
    const std::function<void(const xaml::DependencyObject&)> look = [&](const xaml::DependencyObject& part) {
        const auto element = part.try_as<xaml::UIElement>();
        if (element && (element.Visibility() == xaml::Visibility::Collapsed || element.Opacity() == 0)) {
            return;
        }
        if (part.try_as<xaml::Controls::ListView>()) {
            return;  // it goes on beside the window
        }
        const auto words = part.try_as<xaml::Controls::TextBlock>();
        const auto isIcon = [](wchar_t letter) { return letter >= 0xE000 && letter < 0xF900; };
        if (words && !words.Text().empty() && !isIcon(words.Text()[0]) && words.ActualWidth() > 0) {
            xaml::Controls::TextBlock whole;
            whole.Text(words.Text());
            whole.FontSize(words.FontSize());
            whole.FontFamily(words.FontFamily());
            whole.TextWrapping(words.TextWrapping());
            const bool wraps = words.TextWrapping() != xaml::TextWrapping::NoWrap;
            constexpr float Unlimited = std::numeric_limits<float>::infinity();
            whole.Measure({wraps ? static_cast<float>(std::ceil(words.ActualWidth())) : Unlimited, Unlimited});
            const auto size = whole.DesiredSize();
            bool isWhole = true;
            bool isInScroller = false;
            for (auto around = VisualTreeHelper::GetParent(part).try_as<xaml::FrameworkElement>(); around;
                 around = VisualTreeHelper::GetParent(around).try_as<xaml::FrameworkElement>()) {
                if (around.try_as<xaml::Controls::Canvas>()) {
                    break;
                }
                const auto at = words.TransformToVisual(around).TransformBounds({0, 0, size.Width, size.Height});
                const bool fitsAcross = at.X >= -Rounding && at.X + at.Width <= around.ActualWidth() + Rounding;
                const bool fitsDown = at.Y >= -Rounding && at.Y + at.Height <= around.ActualHeight() + Rounding;
                if (const auto scroller = around.try_as<xaml::Controls::ScrollViewer>()) {
                    using xaml::Controls::ScrollBarVisibility;  // what is further off can be scrolled to, if a bar says so
                    isWhole = isWhole && (fitsAcross || scroller.HorizontalScrollBarVisibility() == ScrollBarVisibility::Auto) &&
                              (fitsDown || scroller.VerticalScrollBarVisibility() == ScrollBarVisibility::Auto);
                    break;
                }
                isInScroller = isInScroller || around.try_as<xaml::Controls::ScrollContentPresenter>();
                isWhole = isWhole && (isInScroller || (fitsAcross && fitsDown));
                if (around == window) {
                    break;
                }
            }
            if (!isWhole) {
                found.push_back(std::wstring(words.Text()));
            }
        }
        for (int i = 0; i < VisualTreeHelper::GetChildrenCount(part); ++i) {
            look(VisualTreeHelper::GetChild(part, i));
        }
    };
    look(window);
    return found;
}

// Windows' own text size goes up to 225 percent.
template <int Percent>
void showsAllWords() {
    const probe::LargeText text(Percent);
    Editor editor(recordedFrames(12), Percent);
    const auto content = editor.window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>();
    const HWND window = editor.window.window().window();
    for (const int width : {1136, 1024, 640}) {
        SetWindowPos(window, nullptr, 0, 0, MulDiv(width, static_cast<int>(GetDpiForWindow(window)), 96), 700, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        for (const Tool tool : {Tool::Select, Tool::Zoom, Tool::Freeze, Tool::Fill, Tool::Crop, Tool::Words, Tool::Box}) {
            editor.use(tool);
            std::vector<std::wstring> cut;
            // What has only just come in still has to grow, as it would have by itself.
            const bool isRight = editor.until([&] {
                text.enlarge(content);
                editor.window.fitText();
                (void)editor.window.step(20);
                cut = cutOffIn(content);
                return cut.empty() && content.ActualWidth() < width;
            }, 5s);
            for (const std::wstring& each : cut) {
                std::fprintf(stderr, "at %d %% and %d pixels with tool %d this isn't whole: %ls\n", Percent, width, static_cast<int>(tool), each.c_str());
            }
            CHECK(isRight);
        }
    }
}

// Even if one of them needs a second row for its options.
void keepsThePictureStillBetweenTools() {
    Editor editor(recordedFrames(4), 150);
    const HWND window = editor.window.window().window();
    const auto resize = [&](int width) {
        SetWindowPos(window, nullptr, 0, 0, MulDiv(width, static_cast<int>(GetDpiForWindow(window)), 96), 700, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        CHECK(editor.until([&] { return std::abs(editor.content().ActualWidth() - width) < 40; }));
    };
    const auto row = part<xaml::FrameworkElement>(editor.content(), L"OptionsRow");
    const auto heightWith = [&](Tool tool) {
        editor.use(tool);
        for (int i = 0; i < 5; ++i) {
            (void)editor.window.step(10);
        }
        return row.ActualHeight();
    };
    resize(640);
    const double alone = heightWith(Tool::Select);
    const double most = heightWith(Tool::Words);
    CHECK(most > alone && heightWith(Tool::Select) == most && heightWith(Tool::Zoom) == most);
    resize(700);  // another width, where the others can need fewer rows
    CHECK(heightWith(Tool::Select) == alone);
}

// There the commands stand without their words.
void reachesEverythingOnASmallScreen() {
    Editor editor(recordedFrames(4));
    const auto content = editor.content();
    const HWND window = editor.window.window().window();
    const int dpi = static_cast<int>(GetDpiForWindow(window));
    SetWindowPos(window, nullptr, 0, 0, MulDiv(640, dpi, 96), MulDiv(480, dpi, 96), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    CHECK(editor.until([&] { return content.ActualWidth() < 640; }));
    for (const wchar_t* const name : {L"Undo", L"Redo", L"Cut", L"Copy", L"Paste", L"Duplicate", L"Delete", L"DeleteEveryOther", L"Reverse", L"PlayBackAndForth",
                                      L"ShowChanges", L"ShowPointer", L"CopyGif", L"SaveAs", L"Save", L"Play", L"SelectAll", L"FillTool", L"TextTool", L"NumbersTool"}) {
        const auto command = part<xaml::FrameworkElement>(content, name);
        const auto isInView = [&] {
            const auto at = command.TransformToVisual(content).TransformPoint({0, 0});
            return command.ActualWidth() >= 28 && command.ActualHeight() >= 28 && at.X >= 0 && at.X + command.ActualWidth() <= content.ActualWidth();
        };
        if (!editor.until(isInView, 5s)) {
            std::fprintf(stderr, "%ls can't be reached\n", name);
            CHECK(false);
        }
    }
}

// Also after a change while the window is open.
void hasReadableWordsInEveryTheme() {
    Editor editor(recordedFrames(4));
    for (const auto theme : {xaml::ElementTheme::Dark, xaml::ElementTheme::Light, xaml::ElementTheme::Dark}) {
        editor.window.window().setTheme(theme);
        for (const wchar_t* const name : {L"TimeHeader", L"PictureHeader", L"ShowPointer", L"SelectTool", L"SaveAs"}) {
            const auto words = snip::controls::findInside<xaml::Controls::ContentPresenter>(part<xaml::Controls::Control>(editor.content(), name));
            const auto isReadable = [&] {
                const auto color = words.Foreground().as<xaml::Media::SolidColorBrush>().Color();
                return theme == xaml::ElementTheme::Dark ? color.G > 0xC0 : color.G < 0x40;
            };
            if (!editor.until(isReadable, 5s)) {
                std::fprintf(stderr, "%ls can't be read in the %s theme\n", name, theme == xaml::ElementTheme::Dark ? "dark" : "light");
                CHECK(false);
            }
        }
    }
}

void opensItsListInItsOwnTheme() {
    Editor editor(recordedFrames(4));
    const auto root = editor.window.window().root();
    const auto themeOfList = [&] {
        const auto open = xaml::Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root.XamlRoot());
        return open.Size() == 0 ? xaml::ElementTheme::Default : open.GetAt(0).Child().as<xaml::FrameworkElement>().ActualTheme();
    };
    for (const auto theme : {xaml::ElementTheme::Dark, xaml::ElementTheme::Light}) {
        editor.window.window().setTheme(theme);
        editor.window.menu().open(editor.content(), {40, 40});
        CHECK(editor.until([&] { return themeOfList() == theme; }));
        editor.window.menu().menu().Hide();
        CHECK(editor.until([&] { return themeOfList() == xaml::ElementTheme::Default; }));
    }
}

// The line around the picture is only for someone who came there with the keyboard.
void showsTheFocusOnlyToTheKeyboard() {
    using xaml::FocusState;
    Editor editor(recordedFrames(4));
    const auto content = editor.window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto picture = part<xaml::Controls::Border>(content, L"PicturePlace").Child().as<xaml::Controls::Control>();
    const auto list = part<xaml::Controls::ListView>(content, L"Strip");
    CHECK(editor.until([&] { return list.ContainerFromIndex(1) != nullptr; }));
    const auto frame = list.ContainerFromIndex(1).as<xaml::Controls::Control>();

    frame.Focus(FocusState::Pointer);
    editor.window.picture().focus();
    CHECK(picture.FocusState() == FocusState::Pointer);
    frame.Focus(FocusState::Keyboard);
    editor.window.picture().focus();
    CHECK(picture.FocusState() == FocusState::Keyboard);
}

// With keys as Windows sends them, and before anybody has clicked on anything. The focus stays within
// this program, since its window isn't the one in front.
void takesKeysAsSoonAsItIsOpen() {
    Editor editor(recordedFrames(4));
    const HWND window = editor.window.window().window();
    SetFocus(window);
    // The controls take keys once they are loaded, which is sooner than anybody can press one.
    const auto content = editor.window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto picture = part<xaml::Controls::Border>(content, L"PicturePlace").Child().as<xaml::Controls::Control>();
    CHECK(editor.until([&] { return picture.FocusState() != xaml::FocusState::Unfocused; }));
    pressKey(window, VK_DELETE);
    CHECK(editor.until([&] { return editor.model().clip().frames.size() == 3; }));
    pressKey(window, VK_RIGHT);
    CHECK(editor.until([&] { return editor.model().current() == 1; }));
}

// Beside the buttons, on the picture, or wherever else there is nothing to click on.
void takesKeysAfterAClickOnNothing() {
    Editor editor(recordedFrames(4));
    const HWND window = editor.window.window().window();
    SetFocus(window);
    const auto content = editor.window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto picture = part<xaml::Controls::Border>(content, L"PicturePlace").Child().as<xaml::Controls::Control>();
    CHECK(editor.until([&] { return picture.FocusState() != xaml::FocusState::Unfocused; }));
    clickOnNothing(content);
    pressKey(window, VK_DELETE);
    CHECK(editor.until([&] { return editor.model().clip().frames.size() == 3; }));
    clickOnNothing(content);
    pressKey(window, 'Z', {VK_CONTROL});
    CHECK(editor.until([&] { return editor.model().clip().frames.size() == 4; }));
    clickOnNothing(content);
    pressKey(window, VK_END);  // which a scrolling area would use for itself
    CHECK(editor.until([&] { return editor.model().current() == 3; }));
    clickOnNothing(content);
    pressKey(window, VK_SPACE);  // and this is for no button
    CHECK(editor.until([&] { return editor.model().isPlaying(); }));
    clickOnNothing(content);
    pressKey(window, VK_SPACE);
    CHECK(editor.until([&] { return !editor.model().isPlaying(); }));
    CHECK(editor.model().clip().frames.size() == 4);

    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Freeze part of the picture"); }));
    editor.model().beginStroke({2, 2});
    editor.model().endStroke(true);
    CHECK(editor.model().look(Command::Undo).isOn);
    clickOnNothing(content);
    pressKey(window, 'Z', {VK_CONTROL});
    CHECK(editor.until([&] { return !editor.model().look(Command::Undo).isOn; }));
    clickOnNothing(content);
    pressKey(window, VK_ESCAPE);
    CHECK(editor.until([&] { return editor.model().tool() == Tool::Select; }));
}

// The end of a short GIF leaves room in the strip, and a click there must not get to the list.
void knowsWhatIsBesideTheFrames() {
    using xaml::Media::VisualTreeHelper;
    Editor editor(recordedFrames(4));
    const auto content = editor.window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto list = part<xaml::Controls::ListView>(content, L"Strip");
    CHECK(editor.until([&] { return list.ContainerFromIndex(3) != nullptr; }));
    const auto scroller = snip::controls::findInside<xaml::Controls::ScrollViewer>(list);
    const auto ground = VisualTreeHelper::GetChild(scroller, 0);
    const auto place = list.TransformToVisual(nullptr).TransformPoint({static_cast<float>(list.ActualWidth()) - 40, 40});
    bool isOnGround = false;
    for (const auto& each : VisualTreeHelper::FindElementsInHostCoordinates(place, content)) {
        isOnGround = isOnGround || each == ground;
        CHECK(!each.try_as<xaml::Controls::ListViewItem>() && !each.try_as<xaml::Controls::Primitives::Thumb>());
    }
    CHECK(isOnGround);
}

// Enter and Esc end typing, and then the keys are for the frames again.
void givesTheKeysBackAfterATime() {
    Editor editor(recordedFrames(4));
    const auto content = editor.window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto delay = part<xaml::Controls::TextBox>(content, L"Delay");
    const auto isIn = [&] { return delay.FocusState() != xaml::FocusState::Unfocused; };
    // Windows' controls take it once they have been laid out.
    const auto goIn = [&] { return editor.until([&] { return delay.Focus(xaml::FocusState::Programmatic) && isIn(); }); };
    editor.model().select(1);
    CHECK(goIn());
    CHECK(!editor.window.press(VirtualKey::Delete, false, false));  // it is for the words in the box
    delay.Text(L"0.7");
    CHECK(editor.window.boxes().press(Setting::Delay, VirtualKey::Enter) && !isIn() && delay.Text() == L"0.70 s");
    CHECK(editor.model().clip().frames[1].delay == Hundredths{70});
    CHECK(editor.window.press(VirtualKey::Delete, false, false) && editor.model().clip().frames.size() == 3);

    CHECK(goIn());
    delay.Text(L"5");
    CHECK(editor.window.boxes().press(Setting::Delay, VirtualKey::Escape) && !isIn() && delay.Text() == L"0.04 s");
    CHECK(editor.model().clip().frames[1].delay == Hundredths{4});
    CHECK(goIn());
    CHECK(editor.window.boxes().press(Setting::Delay, VirtualKey::Up) && isIn() && delay.Text() == L"0.05 s");
    CHECK(!editor.window.boxes().press(Setting::Delay, VirtualKey::Number1));
}

void saysWhatIsMeant() {
    Editor editor(recordedFrames(4));
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Show changes"); }));
    CHECK(editor.model().current() == 1);
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Green marks what stays the same. The green isn't in the GIF.", UIA_TextControlTypeId) &&
               reader.press(L"Previous frame") &&
               reader.has(L"Everything in the first frame is new, so nothing is green.", UIA_TextControlTypeId) &&
               reader.toggle(L"Show changes") && reader.toggle(L"Freeze part of the picture") &&
               reader.has(L"Paint over what should stay still.", UIA_TextControlTypeId);
    }));
    CHECK(editor.model().current() == 0 && editor.window.press(VirtualKey::Right, false, true));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Only in the 2 chosen frames", UIA_CheckBoxControlTypeId);
    }));
}

void cropsAndFreezes() {
    Editor editor(recordedFrames(4));
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Crop"); }));
    CHECK(editor.model().tool() == Tool::Crop);
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Crop area, 320 by 180 pixels, 0 from the left, 0 from the top", UIA_ImageControlTypeId) && reader.isOn(L"Cancel") &&
               reader.has(L"Distance from the left", UIA_EditControlTypeId);
    }));
    editor.window.picture().focus();
    for (int i = 0; i < 20; ++i) {
        CHECK(editor.window.press(VirtualKey::Left, false, true) && editor.window.press(VirtualKey::Up, false, true));
    }
    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.window.press(VirtualKey::Down, false, false));
    CHECK(editor.model().cropFrame() == Area(1, 1, 301, 161) && editor.model().current() == 0);
    CHECK(editor.window.press(VirtualKey::Enter, false, false) && editor.model().tool() == Tool::Select);
    CHECK(editor.until([&] { return editor.window.picture().shown()->width() == 300; }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Finished GIF, 300 by 160 pixels, 4 frames, 0.16 seconds, 1.4 MB", UIA_GroupControlTypeId);
    }));

    editor.window.press(VirtualKey::Right, false, false);
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Freeze part of the picture"); }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Brush size", UIA_SliderControlTypeId) && reader.has(L"Paint over what should stay still.", UIA_TextControlTypeId);
    }));
    editor.model().beginStroke({2, 2});
    editor.model().endStroke(true);
    const auto colorIn = [&](std::size_t frame) {
        const Clip& clip = editor.model().clip();
        return colorAt(FrameRenderer(clip).render(clip.frames[frame]), 0);
    };
    CHECK(colorIn(0) == 2 && colorIn(1) == 2 && colorIn(3) == 2);  // what the second frame shows, in all
    CHECK(editor.window.press(VirtualKey::Escape, false, false) && editor.model().tool() == Tool::Select);
    CHECK(editor.window.press(VirtualKey::Z, true, false));
    CHECK(colorIn(0) == 1 && colorIn(3) == 4);
}

void blurs() {
    Editor editor(recordedFrames(5));
    const auto content = editor.window.window().root().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto place = part<xaml::UIElement>(content, L"Hiding");
    CHECK(editor.shows(1) && place.Visibility() == xaml::Visibility::Collapsed);
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.toggle(L"Blur part of the picture") && reader.has(L"Drag over what should be hidden.", UIA_TextControlTypeId) &&
               !reader.isOn(L"Undo") && reader.hasNo(L"Brush size", UIA_SliderControlTypeId);
    }));
    editor.model().beginStroke({-1, -1});
    editor.model().moveStroke({400, 400});
    editor.window.press(VirtualKey::Right, false, false);  // the window shows what the model says
    CHECK(place.Visibility() == xaml::Visibility::Visible);
    // White, the accent color and black, one around the other, and all of them around the picture.
    const auto inside = part<xaml::FrameworkElement>(content, L"Shown");
    double width = inside.ActualWidth();
    for (const auto& each : place.as<xaml::Controls::Canvas>().Children()) {
        const auto line = each.as<xaml::Shapes::Rectangle>();
        CHECK(line.StrokeThickness() > 0 && std::abs(line.Width() - width - 2 * line.StrokeThickness()) < 0.01);
        width = line.Width();
    }
    editor.model().endStroke(false);
    editor.window.press(VirtualKey::Left, false, false);
    CHECK(place.Visibility() == xaml::Visibility::Collapsed && editor.model().tool() == Tool::Blur);
    editor.model().beginStroke({-1, -1});
    editor.model().moveStroke({400, 400});
    editor.model().endStroke(true, 3);
    // All of it is hidden, so all frames look alike, and there is only one.
    CHECK(editor.window.press(VirtualKey::Escape, false, false) && editor.model().tool() == Tool::Select);
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.has(L"Frame 1 of 1", UIA_TextControlTypeId); }));
    CHECK(editor.model().clip().hides);
    CHECK(editor.window.press(VirtualKey::Z, true, false) && editor.shows(1) && editor.model().clip().frames.size() == 5);

    CHECK(editor.window.press(VirtualKey::Right, false, true));
    editor.use(Tool::Blur);
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.has(L"Only in the 2 chosen frames", UIA_CheckBoxControlTypeId); }));
    editor.model().beginStroke({-1, -1});
    editor.model().moveStroke({400, 400});
    editor.model().endStroke(true, 4);
    editor.window.press(VirtualKey::Z, true, false);
    editor.window.press(VirtualKey::Y, true, false);
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Only in this frame", UIA_CheckBoxControlTypeId) &&
               reader.has(L"Frame 1 of 4", UIA_TextControlTypeId);
    }));
    CHECK(editor.window.press(VirtualKey::Escape, false, false) && editor.model().tool() == Tool::Select);
}

void trimsWithTheKeyboard() {
    Editor editor(recordedFrames(30));
    editor.window.picture().focus();
    editor.model().select(4);
    editor.window.press(VirtualKey::Right, false, false);  // the strip follows
    FrameStrip& strip = editor.window.strip();
    CHECK(!strip.moveFocus(false));  // it isn't there yet
    CHECK(editor.asNarrator([](const Reader& reader) {
        const auto item = reader.find(L"Frame 6 of 30, 0.04 seconds", UIA_ListItemControlTypeId);
        return item && SUCCEEDED(item->SetFocus());
    }));
    CHECK(editor.until([&] { return strip.hasFocus(); }));
    CHECK(strip.moveFocus(true));  // to the start
    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.window.press(VirtualKey::Right, false, false));
    CHECK(editor.model().kept().first == 2 && editor.model().clip().frames.size() == 30);
    CHECK(editor.window.press(VirtualKey::Left, false, false) && editor.model().kept().first == 1);
    CHECK(editor.window.press(VirtualKey::Escape, false, false) && editor.model().kept().count == 30);
    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.window.press(VirtualKey::Enter, false, false));
    CHECK(editor.model().clip().frames.size() == 29 && editor.shows(2));
    CHECK(strip.moveFocus(false) && strip.moveFocus(false));  // over a frame to the end
    CHECK(editor.window.press(VirtualKey::Left, false, false) && editor.model().kept().count == 28);
    CHECK(strip.moveFocus(true) && editor.model().clip().frames.size() == 28);  // it counts when the end is left
}

void playsTheClip() {
    Editor editor(recordedFrames(5));
    editor.window.run(Command::Play);
    std::size_t furthest = 0;
    const bool moves = editor.until(
        [&] {
            furthest = std::max(furthest, editor.model().current());
            return furthest == 4 && editor.model().current() == 0;  // and starts again
        },
        5s);
    CHECK(moves);
    editor.window.run(Command::Play);
    const std::size_t stopped = editor.model().current();
    CHECK(isSelected(editor, {{.first = stopped}}) && editor.shows(static_cast<Rgb>(stopped) + 1));
}

void closesAtOnceWithoutChanges() {
    Editor editor(recordedFrames(4));
    const HWND window = editor.window.window().window();
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(!editor.until([] { return false; }, 5s));
    CHECK(editor.window.window().window() == nullptr && editor.app.sent.empty());  // nothing was changed

}

// Closes a window with changes and answers the question.
void closeAndAnswer(Editor& editor, const wchar_t* answer) {
    editor.window.run(Command::Delete);
    PostMessageW(editor.window.window().window(), WM_CLOSE, 0, 0);
    CHECK(editor.until([&] { return editor.window.life().isAsking(); }));
    // Often before it is quite open, which has to do.
    CHECK(editor.asNarrator([&](const Reader& reader) {
        return reader.has(L"Do you want to save changes to this GIF?", UIA_TextControlTypeId) && reader.press(answer);
    }));
    editor.until([&] { return !editor.window.life().isAsking(); });
    CHECK(!editor.window.life().isAsking());
}

// Edit comes while the click on X still waits to be handled. What is wanted last counts.
void staysIfItIsWantedAgain() {
    Editor editor(recordedFrames(4));
    const HWND window = editor.window.window().window();
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(editor.hear(What::ShowEditor));
    editor.until([] { return false; }, 200ms);
    CHECK(editor.window.window().window() == window && IsWindowVisible(window));
    // The other way round it is closed, and says so before it is gone.
    editor.window.close();
    CHECK(!editor.hear(What::ShowEditor) && !editor.hear(What::ShowEditor));
    CHECK(!editor.until([] { return false; }, 5s) && editor.window.window().window() == nullptr);
}

void staysOpenAfterCancel() {
    Editor editor(recordedFrames(4));
    closeAndAnswer(editor, L"Cancel");
    editor.until([] { return false; }, 300ms);
    CHECK(IsWindowVisible(editor.window.window().window()) && editor.model().hasUnsavedChanges() && editor.app.sent.empty());
    editor.window.run(Command::Undo);
    CHECK(!editor.model().hasUnsavedChanges());
}

void dropsChangesIfTold() {
    Editor editor(recordedFrames(4));
    closeAndAnswer(editor, L"Don't save");
    editor.until([] { return false; }, 5s);
    CHECK(editor.window.window().window() == nullptr && editor.app.sent.empty());
}

void savesAtTheEnd() {
    Editor editor(recordedFrames(4));
    closeAndAnswer(editor, L"Save");
    CHECK(editor.until([&] { return editor.app.sent.size() == 1; }) && editor.app.sent[0].what == What::SaveGif);
    editor.hear(What::GifSaved);
    editor.until([] { return false; }, 5s);
    CHECK(editor.window.window().window() == nullptr && editor.app.sent.size() == 1);
}

void savesAndSaysWhatWentWrong() {
    Editor editor(recordedFrames(4));
    editor.window.run(Command::Delete);
    editor.window.run(Command::Save);
    CHECK(editor.until([&] { return editor.app.sent.size() == 1; }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Finishing the GIF", UIA_TextControlTypeId) && !reader.isOn(L"Save");
    }));
    editor.hear(What::GifNotSaved, SaveFailure::DiskFull);
    CHECK(editor.until([&] { return editor.window.life().problem().has_value(); }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Couldn't save the changes.\nThe disk is full.", UIA_TextControlTypeId) &&
               reader.hasNo(L"Finishing the GIF", UIA_TextControlTypeId) && reader.press(L"Close");
    }));
    CHECK(editor.until([&] { return !editor.window.life().problem(); }) && editor.model().hasUnsavedChanges());

    // Closed with a full disk: it hides, tells the app, and is there again when asked for.
    editor.window.run(Command::DeleteEveryOther);
    editor.files->full = true;
    const HWND window = editor.window.window().window();
    editor.window.run(Command::Save);
    editor.window.close();
    CHECK(!IsWindowVisible(window));
    CHECK(editor.until([&] { return editor.app.sent.size() == 2; }) && editor.app.sent[1].what == What::GifNotSaved);
    CHECK(editor.hear(What::ShowEditor) && IsWindowVisible(window));  // before the app has its answer
    CHECK(editor.model().hasUnsavedChanges() && editor.window.life().problem()->why == SaveFailure::DiskFull);

    editor.files->full = false;
    editor.window.run(Command::Save);
    editor.window.close();
    editor.until([] { return false; }, 5s);
    CHECK(editor.window.window().window() == nullptr && editor.app.sent.size() == 3);
}

const std::map<std::string, void (*)()> Tests{
    {"tellsNarratorWhatThereIs", tellsNarratorWhatThereIs},
    {"editsWithNarrator", editsWithNarrator},
    {"changesTheSize", changesTheSize},
    {"playsFasterAndSlower", playsFasterAndSlower},
    {"changesTheColors", changesTheColors},
    {"zooms", zooms},
    {"knowsTheMenu", knowsTheMenu},
    {"asksWhereToSave", asksWhereToSave},
    {"drawsOnThePicture", drawsOnThePicture},
    {"writesOnThePicture", writesOnThePicture},
    {"choosesColors", choosesColors},
    {"knowsTheKeys", knowsTheKeys},
    {"saysWhatHappens", saysWhatHappens},
    {"savesWhatWasBegun", savesWhatWasBegun},
    {"fitsWhateverTheSize", fitsWhateverTheSize},
    {"showsAllWords", showsAllWords<100>},
    {"showsAllWordsAt150Percent", showsAllWords<150>},
    {"showsAllWordsAt225Percent", showsAllWords<225>},
    {"keepsThePictureStillBetweenTools", keepsThePictureStillBetweenTools},
    {"reachesEverythingOnASmallScreen", reachesEverythingOnASmallScreen},
    {"opensItsListInItsOwnTheme", opensItsListInItsOwnTheme},
    {"hasReadableWordsInEveryTheme", hasReadableWordsInEveryTheme},
    {"showsTheFocusOnlyToTheKeyboard", showsTheFocusOnlyToTheKeyboard},
    {"takesKeysAsSoonAsItIsOpen", takesKeysAsSoonAsItIsOpen},
    {"takesKeysAfterAClickOnNothing", takesKeysAfterAClickOnNothing},
    {"knowsWhatIsBesideTheFrames", knowsWhatIsBesideTheFrames},
    {"givesTheKeysBackAfterATime", givesTheKeysBackAfterATime},
    {"saysWhatIsMeant", saysWhatIsMeant},
    {"cropsAndFreezes", cropsAndFreezes},
    {"blurs", blurs},
    {"trimsWithTheKeyboard", trimsWithTheKeyboard},
    {"playsTheClip", playsTheClip},
    {"closesAtOnceWithoutChanges", closesAtOnceWithoutChanges},
    {"staysIfItIsWantedAgain", staysIfItIsWantedAgain},
    {"staysOpenAfterCancel", staysOpenAfterCancel},
    {"dropsChangesIfTold", dropsChangesIfTold},
    {"savesAtTheEnd", savesAtTheEnd},
    {"savesAndSaysWhatWentWrong", savesAndSaysWhatWentWrong},
};

// Where every thread of a process is, for a debugger. It goes into the folder for temporary files.
void keepDump(HANDLE process, const std::string& name) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / ("EditorWindowTests " + name + ".dmp");
    const snip::Handle dump(CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    const bool isKept = MiniDumpWriteDump(process, GetProcessId(process), dump.get(),
                                          static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory),
                                          nullptr, nullptr, nullptr) != FALSE;
    std::fprintf(stderr, isKept ? "a dump of it is in \"%s\"\n" : "\"%s\" couldn't be written\n", file.filename().string().c_str());
}

// Each in a process of its own, as in the app: Windows' controls don't take a second window well
// once the first one was closed.
bool passesApart(const std::string& name) {
    const snip::Handle process = startAgain(thisProgram(), std::wstring(name.begin(), name.end()), 0);
    if (WaitForSingleObject(process.get(), 200'000) != WAIT_OBJECT_0) {
        std::fprintf(stderr, "%s took too long\n", name.c_str());
        keepDump(process.get(), name);
        TerminateProcess(process.get(), 1);
        WaitForSingleObject(process.get(), INFINITE);
    }
    return exitCodeOf(process) == 0;
}

int run(void (*test)()) {
    try {
        const snip::controls::Controls controls;
        test();
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int count, char** arguments) {
    if (count == 2) {
        return run(Tests.at(arguments[1]));
    }
    std::map<std::string, std::future<bool>> results;
    for (const auto& [name, test] : Tests) {
        results[name] = std::async(std::launch::async, passesApart, name);
    }
    for (auto& [name, passes] : results) {
        if (!passes.get()) {
            std::fprintf(stderr, "%s didn't pass\n", name.c_str());
            CHECK(false);
        }
    }
    return checkResult();
}
