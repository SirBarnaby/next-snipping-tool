// The GIF editor with a made-up recording. Nothing reaches the screen.
//
//   EditGif parts                          everything in the window as Narrator finds it
//   EditGif pictures <folder> light|dark [scale] [text]
//                                          the window in every state, as it draws itself, for example
//                                          with 1.5 at 150% scaling and with 225 at the largest text
//   EditGif long                           opening, scrolling and editing 3,000 frames
//   EditGif large                          making pictures of 4K frames that all move, freezing and blurring them
//
// Pictures only work while the PC is unlocked and its display is on.

#include "ControlsPicture.h"
#include "LargeText.h"
#include "Timing.h"

#include "recorder/FrameRenderer.h"
#include "recorder/RecordingFiles.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/window/EditorWindow.h"
#include "win/Clock.h"

#include <objbase.h>
#include <uiautomation.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <vector>

using namespace snip::recorder;
using namespace snip::recorder::editor;
using probe::ComPtr;
using probe::require;
using probe::ticks;
using probe::toMs;
using snip::Image;

namespace {

// ---- A recording ----

void fill(Image& image, int left, int top, int width, int height, std::uint32_t color) {
    for (int y = std::max(top, 0); y < std::min(top + height, static_cast<int>(image.height())); ++y) {
        for (int x = std::max(left, 0); x < std::min(left + width, static_cast<int>(image.width())); ++x) {
            std::memcpy(&image.row(static_cast<std::uint32_t>(y))[static_cast<std::size_t>(x) * 4], &color, 4);
        }
    }
}

// A window with lines of text, one more every few frames, and a bar that fills up.
class Scene {
public:
    Scene(std::uint32_t width, std::uint32_t height) : picture_(width, height) {
        fill(picture_, 0, 0, w(), h(), 0xFF2D6A9F);
        fill(picture_, w() / 10, h() / 10, w() * 8 / 10, h() * 8 / 10, 0xFFFFFFFF);
        fill(picture_, w() / 10, h() / 10, w() * 8 / 10, 32, 0xFFE6E6E6);
    }

    const Image& frame(int number) {
        const int lines = (h() * 8 / 10 - 100) / 20;
        const int line = number / 4 % lines;
        if (number % 4 == 0) {
            fill(picture_, w() / 10 + 16, h() / 10 + 48 + line * 20, w() * 7 / 10, 14, 0xFFFFFFFF);
        }
        for (int word = number % 4 * 3; word < number % 4 * 3 + 3; ++word) {
            const int length = 24 + (number * 7 + word * 13) % 40;
            fill(picture_, w() / 10 + 16 + word * w() / 20, h() / 10 + 50 + line * 20, std::min(length, w() / 20 - 6), 9, 0xFF404040);
        }
        fill(picture_, w() / 10 + 16, h() * 9 / 10 - 24, w() * 7 / 10, 8, 0xFFE6E6E6);
        fill(picture_, w() / 10 + 16, h() * 9 / 10 - 24, w() * 7 / 10 * (number % 100) / 100, 8, 0xFF0078D7);
        return picture_;
    }

private:
    [[nodiscard]] int w() const { return static_cast<int>(picture_.width()); }
    [[nodiscard]] int h() const { return static_cast<int>(picture_.height()); }
    Image picture_;
};

Clip record(std::uint32_t width, std::uint32_t height, int frames, std::unique_ptr<BlockSource> blocks) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(width, height, std::move(blocks));
    Scene scene(width, height);
    std::vector<std::byte> arrow(16 * 16 * 4, std::byte{0xFF});
    const auto pointer = std::make_shared<const PointerShape>(PointerShape::fromColor(16, 16, arrow, 64));
    for (int i = 0; i < frames; ++i) {
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(scene.frame(i))),
                               .pointer = {.shape = pointer, .left = 40 + i % 200, .top = 60 + i % 90},
                               .delay = Hundredths{i % 7 == 0 ? 20 : 5}});
    }
    clip.view.crop = clip.store->area();
    return clip;
}

struct Folder {
    Folder() { std::filesystem::create_directory(path); }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / (L"EditGif " + std::to_wstring(GetCurrentProcessId()));
};

// Takes everything and answers only when it is told to.
struct SilentApp final : SaveDesk::App {
    bool isThere() override { return true; }
    bool send(const snip::link::Message&) override { return true; }
    void start() override {}
};

struct Editor {
    explicit Editor(const Clip& clip, int textPercent = 100)
        : window({.recording = {.clip = clip, .gifBytes = 1'468'006, .number = 1, .saved = {.place = L"D:\\Client work\\Recording 1.gif", .stamp = 1}},
                  .newFile = [this] { return std::make_shared<EditedGif>(folder.path); },
                  .unseen = true,
                  .textPercent = textPercent},
                 app) {
        window.window().show();
    }
    void wait(const std::function<bool()>& holds, double mostMs = 10000) {
        const auto start = ticks();
        while (!holds() && toMs(ticks() - start) < mostMs) {
            (void)window.step(5);
        }
    }
    void wait(double ms) {
        wait([] { return false; }, ms);
    }

    Folder folder;
    SilentApp app;
    EditorWindow window;
};

// ---- Everything in the window ----

std::wstring wordsOf(IUIAutomationElement& element, HRESULT (IUIAutomationElement::*get)(BSTR*)) {
    BSTR words = nullptr;
    (element.*get)(&words);
    const std::wstring result = words ? words : L"";
    SysFreeString(words);
    return result;
}

void print(IUIAutomationTreeWalker& walker, IUIAutomationElement& element, const RECT& window, int depth) {
    RECT place{};
    element.get_CurrentBoundingRectangle(&place);
    BOOL isOn = FALSE;
    BOOL takesFocus = FALSE;
    element.get_CurrentIsEnabled(&isOn);
    element.get_CurrentIsKeyboardFocusable(&takesFocus);
    std::printf("%*s%ls \"%ls\" %ld,%ld %ldx%ld%s%s %ls\n", depth * 2, "",
                wordsOf(element, &IUIAutomationElement::get_CurrentLocalizedControlType).c_str(),
                wordsOf(element, &IUIAutomationElement::get_CurrentName).c_str(), place.left - window.left,
                place.top - window.top, place.right - place.left, place.bottom - place.top, isOn ? "" : " off",
                takesFocus ? " focusable" : "", wordsOf(element, &IUIAutomationElement::get_CurrentAcceleratorKey).c_str());
    ComPtr<IUIAutomationElement> child;
    walker.GetFirstChildElement(&element, &child);
    while (child) {
        print(walker, *child.Get(), window, depth + 1);
        ComPtr<IUIAutomationElement> next;
        walker.GetNextSiblingElement(child.Get(), &next);
        child = next;
    }
}

void printParts(HWND window) {
    require(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    {
        ComPtr<IUIAutomation> automation;
        require(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)), "UI Automation");
        ComPtr<IUIAutomationTreeWalker> walker;
        require(automation->get_ControlViewWalker(&walker), "a walker");
        RECT place{};
        GetWindowRect(window, &place);
        // From the window itself it doesn't get there while that is cloaked.
        std::vector<HWND> inside;
        EnumChildWindows(
            window,
            [](HWND child, LPARAM all) {
                reinterpret_cast<std::vector<HWND>*>(all)->push_back(child);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&inside));
        for (const HWND each : inside) {
            wchar_t name[100]{};
            GetClassNameW(each, name, 100);
            std::printf("---- %ls\n", name);
            ComPtr<IUIAutomationElement> root;
            require(automation->ElementFromHandle(each, &root), "the window's element");
            print(*walker.Get(), *root.Get(), place, 0);
        }
    }
    CoUninitialize();
}

void showParts(Editor& editor) {
    editor.wait(600);
    auto done = std::async(std::launch::async, printParts, editor.window.window().window());
    editor.wait([&] { return done.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }, 30000);
    done.get();
}

// ---- How long things take ----

// How long the window's thread is busy at a time, which is what makes scrolling stutter.
void timeSteps(Editor& editor, const char* what, int steps, const std::function<void(int)>& act) {
    probe::Samples times(what);
    for (int i = 0; i < steps; ++i) {
        const auto start = ticks();
        act(i);
        while (editor.window.step(0) && GetQueueStatus(QS_ALLINPUT) != 0) {
        }
        times.add(toMs(ticks() - start));
        editor.wait(8);
    }
    times.print();
}

// Paints a line across the picture and lets go of the brush.
void freeze(EditorModel& model, double left, double top, double right, int brush, const char* what) {
    model.choose(Tool::Freeze);
    model.set(Setting::Brush, brush);
    const auto start = ticks();
    model.beginStroke({left, top});
    model.moveStroke({right, top});
    const auto painted = ticks();
    model.endStroke(true);
    std::printf("%-44s painting %.0f ms, letting go %.0f ms\n", what, toMs(painted - start), toMs(ticks() - painted));
    model.run(Command::Undo, snip::now());
}

// The same place as with a wide line that is frozen, and then taken back.
void blur(EditorModel& model, const char* what) {
    model.choose(Tool::Blur);
    model.beginStroke({300, 400});
    model.moveStroke({1500, 600});
    const auto start = ticks();
    model.endStroke(true, 1);
    const double hidden = toMs(ticks() - start);
    const std::size_t frames = model.clip().frames.size();
    model.run(Command::Undo, snip::now());
    std::printf("%s: %.1f ms, and %zu frames are left\n", what, hidden, frames);
}

// Someone who freezes a lot, each time in all frames.
void freezeOften(EditorModel& model, int strokes) {
    const double before = probe::privateMb();
    model.choose(Tool::Freeze);
    model.set(Setting::Brush, 60);
    const auto start = ticks();
    for (int i = 0; i < strokes; ++i) {
        const double top = 150 + i * 16;
        model.beginStroke({250, top});
        model.moveStroke({900.0 + i * 10, top});
        model.endStroke(true);
    }
    const double took = toMs(ticks() - start);
    model.choose(Tool::Select);
    std::printf("%d strokes in all %zu frames: %.0f ms each, %.1f MB together\n", strokes, model.clip().frames.size(),
                took / strokes, probe::privateMb() - before);
}

void measureLong() {
    constexpr int Frames = 3000;
    const Folder pictures;
    const double before = probe::privateMb();
    const auto recording = ticks();
    const Clip clip = record(1920, 1080, Frames, std::make_unique<FileBlocks>(pictures.path));
    std::printf("made %d frames in %.0f ms\n", Frames, toMs(ticks() - recording));

    const auto start = ticks();
    const snip::controls::Controls controls;
    Editor editor(clip);
    const double made = toMs(ticks() - start);
    editor.wait([&] { return editor.window.picture().shown() != nullptr; });
    const double first = toMs(ticks() - start);
    editor.wait([&] { return editor.window.strip().picturesShown() >= 10; });
    std::printf("window made after %.0f ms, large picture after %.0f ms, strip in view after %.0f ms\n", made, first,
                toMs(ticks() - start));
    editor.wait(500);
    std::printf("memory with the list of frames: %.1f MB\n", probe::privateMb() - before);

    using winrt::Windows::System::VirtualKey;
    const auto jump = [&](int frame) {
        editor.window.model().select(static_cast<std::size_t>(frame));
        editor.window.press(VirtualKey::Right, false, false);
    };
    timeSteps(editor, "one frame on", 200, [&](int) { editor.window.press(VirtualKey::Right, false, false); });
    timeSteps(editor, "jump by 97 frames", 30, [&](int i) { jump(i * 97); });
    probe::Samples filled("small pictures after a jump");
    for (int i = 1; i <= 20; ++i) {
        const auto began = ticks();
        jump(i * 140);
        editor.wait([&] { return editor.window.strip().picturesShown() == 0; }, 30);
        editor.wait([&] { return editor.window.strip().picturesShown() >= 10; });
        filled.add(toMs(ticks() - began));
    }
    filled.print();
    timeSteps(editor, "delete a frame", 30, [&](int) { editor.window.press(VirtualKey::Delete, false, false); });
    timeSteps(editor, "undo", 30, [&](int) { editor.window.press(VirtualKey::Z, true, false); });
    editor.window.press(VirtualKey::A, true, false);
    timeSteps(editor, "show or hide the pointer", 10, [&](int) { editor.window.run(Command::ShowPointer); });
    freeze(editor.window.model(), 1600, 1000, 1650, 40, "freeze a clock in all frames");
    freeze(editor.window.model(), 400, 500, 1400, 200, "freeze a wide line in all frames");
    blur(editor.window.model(), "blur a wide place in all frames");
    editor.wait(1000);
    std::printf("memory afterwards: %.1f MB\n", probe::privateMb() - before);

    freezeOften(editor.window.model(), 50);
}

// Every tile of every frame is new, as in a video.
Clip recordVideo(std::uint32_t width, std::uint32_t height, int frames, std::unique_ptr<BlockSource> blocks) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(width, height, std::move(blocks));
    Image picture(width, height);
    for (int i = 0; i < frames; ++i) {
        for (std::uint32_t y = 0; y < height; ++y) {
            const auto row = picture.row(y);
            for (std::uint32_t x = 0; x < width; ++x) {
                const std::uint32_t moved = x + static_cast<std::uint32_t>(i) * 5;
                const std::uint32_t color = 0xFF000000 | (moved * 7 & 0xFF) << 16 | ((moved ^ y) & 0xFF) << 8 | (y * 3 + moved / 4 & 0xFF);
                std::memcpy(&row[x * 4], &color, 4);
            }
        }
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(picture)),
                               .pointer = {},
                               .delay = Hundredths{2}});
    }
    clip.view.crop = clip.store->area();
    return clip;
}

void measureLarge() {
    const Folder pictures;
    const Clip clip = recordVideo(3840, 2160, 60, std::make_unique<FileBlocks>(pictures.path));
    for (const auto& [name, width, height] : {std::tuple("large picture of a 4K frame, fitted", 1016U, 571U),
                                              std::tuple("small picture of a 4K frame", 96U, 54U)}) {
        FrameRenderer renderer(clip, {.width = width, .height = height});
        probe::Samples times(name);
        for (const ClipFrame& frame : clip.frames) {
            const auto start = ticks();
            (void)renderer.render(frame);
            times.add(toMs(ticks() - start));
        }
        times.print();
    }
    const Clip video = recordVideo(1920, 1080, 300, std::make_unique<FileBlocks>(pictures.path));
    EditorModel model(video);
    freeze(model, 400, 500, 1400, 200, "freeze a wide line in 300 frames of video");
    blur(model, "blur a wide place in 300 frames of video");
    freezeOften(model, 20);
}

// ---- What it looks like ----

// Everything that can lie on a picture, over the text in it.
void drawMarks(Editor& editor, const std::function<void(const wchar_t* state)>& save, const std::function<void(const wchar_t* state)>& saveLayer) {
    EditorModel& model = editor.window.model();
    snip::marks::MarkHand& hand = model.marks().hand();
    const auto use = [&](Tool tool) { editor.window.toolOptions().choose(tool); };
    const auto spot = [](double x, double y) { return snip::marks::InkSpot{.x = static_cast<float>(x), .y = static_cast<float>(y)}; };
    const auto drag = [&](double x, double y, double toX, double toY, bool ends = true) {
        model.pressMarks(spot(x, y), 1, 6, false);
        for (int i = 1; i <= 20; ++i) {
            hand.move(spot(x + (toX - x) * i / 20, y + (toY - y) * i / 20), false);
        }
        if (ends) {
            hand.release(true);
        }
        editor.window.picture().refresh();
    };
    use(Tool::Highlighter);
    drag(90, 90, 330, 90);
    use(Tool::Box);
    model.set(Setting::Corner, 12);
    drag(84, 104, 250, 170);
    use(Tool::Ellipse);
    model.set(Setting::Ground, 0xFFCE00);
    model.set(Setting::Opacity, 50);
    drag(420, 60, 540, 130);
    use(Tool::Arrow);
    model.set(Setting::Color, 0x004DE6);
    drag(400, 250, 262, 150);
    use(Tool::Line);
    drag(84, 300, 300, 300);
    use(Tool::Step);
    drag(110, 200, 110, 200);
    drag(110, 240, 110, 240);
    use(Tool::Pen);
    model.pressMarks(spot(340, 180), 1, 6, false);
    for (int i = 1; i <= 60; ++i) {
        hand.move(spot(340 + i * 2.5, 180 + 24 * std::sin(i / 5.0)), false);
    }
    hand.release(true);
    use(Tool::Words);
    model.set(Setting::TextSize, 28);
    model.set(Setting::Ground, 0xFFFFFF);
    drag(410, 240, 410, 240);
    editor.window.picture().layer().type(L"Click here");
    editor.window.picture().refresh();
    save(L"05 writing");
    use(Tool::Box);
    save(L"05 shapes and words");
    drag(300, 210, 390, 330, false);
    save(L"05 a box that is being drawn");
    hand.release(false);
    use(Tool::Select);
    const auto& all = model.clip().marks;
    hand.choose({all[1].mark.id});
    editor.window.picture().refresh();
    save(L"05 a chosen box");
    editor.window.toolOptions().color().open();
    saveLayer(L"05 usual colors");
    editor.window.toolOptions().color().choices().Hide();
    editor.wait(400);
    editor.window.menu().openForMarks(editor.window.window().root().Children().GetAt(0), {300, 200});
    saveLayer(L"05 menu of a mark");
    editor.window.menu().menu().Hide();
    editor.wait(400);
    hand.letGo();
    while (!model.clip().marks.empty()) {  // `all` belongs to the step that is taken back
        editor.window.run(Command::Undo);
    }
}

// Every state of the window, one after the other, each as a picture.
void savePictures(Editor& editor, const std::filesystem::path& folder, const std::wstring& look, double scale, int textPercent) {
    using winrt::Windows::System::VirtualKey;
    using What = snip::link::Message::What;
    snip::controls::ControlsWindow& window = editor.window.window();
    if (look == L"dark") {
        window.setTheme(xaml::ElementTheme::Dark);
    }
    const auto pathOf = [&](const wchar_t* state) { return (folder / (std::wstring(state) + L" " + look + L".png")).wstring(); };
    const probe::LargeText text(textPercent);
    const auto save = [&](const wchar_t* state) {
        editor.wait(400);
        text.enlarge(window.root());
        editor.window.fitText();
        editor.wait(textPercent == 100 ? 0 : 200);
        probe::saveControls(window, pathOf(state), scale);
    };
    const auto saveLayer = [&](const wchar_t* state) {
        editor.wait(700);
        std::printf("%ls: %s\n", state, probe::saveLayer(window, pathOf(state), scale) ? "drawn" : "missing");
    };
    const auto answer = [&](What what, snip::SaveFailure why = {}) {
        (void)editor.window.hear({.what = what, .recording = 1, .why = why, .saved = {.place = L"D:\\Client work\\Recording 1.gif", .stamp = 1}});
        editor.wait(100);
    };
    const auto content = window.root().Children().GetAt(0).as<xaml::FrameworkElement>();

    editor.wait([&] { return editor.window.strip().picturesShown() >= 12; });
    save(L"01 opened");
    editor.window.model().select(4);
    for (int i = 0; i < 3; ++i) {
        editor.window.press(VirtualKey::Right, false, true);
    }
    save(L"02 four frames chosen");
    editor.window.run(Command::Play);
    editor.wait(700);
    save(L"03 playing");
    editor.window.run(Command::Play);
    editor.window.toolOptions().choose(Tool::Crop);
    for (const auto& [setting, value] : {std::pair(Setting::CropLeft, 120), std::pair(Setting::CropTop, 60), std::pair(Setting::CropWidth, 360), std::pair(Setting::CropHeight, 240)}) {
        editor.window.model().set(setting, value);
    }
    save(L"04 cropping");
    editor.window.run(Command::CancelCrop);
    editor.window.toolOptions().choose(Tool::Freeze);
    save(L"05 freezing");
    editor.window.toolOptions().choose(Tool::Blur);
    editor.window.model().beginStroke({150, 80});
    editor.window.model().moveStroke({420, 200});
    editor.window.model().endStroke(true, 1);
    editor.window.model().beginStroke({200, 230});
    editor.window.model().moveStroke({330, 290});
    editor.window.press(VirtualKey::Right, false, false);
    save(L"05 blurring");  // one place is hidden, and another one is being dragged over
    editor.window.model().endStroke(false);
    editor.window.run(Command::Undo);
    editor.window.toolOptions().choose(Tool::Fill);
    save(L"05 filling");
    drawMarks(editor, save, saveLayer);
    editor.window.toolOptions().choose(Tool::Zoom);
    editor.window.picture().zoomTo(400);
    save(L"05 zoomed in");
    editor.window.picture().zoomTo(snip::recorder::editor::Zoom::Fit);
    editor.window.toolOptions().choose(Tool::Select);
    editor.window.run(Command::ShowChanges);
    save(L"06 changes");
    editor.window.run(Command::ShowChanges);

    editor.window.menu().open(part<xaml::FrameworkElement>(content, L"Strip"), {200, 40});
    saveLayer(L"07 menu of a frame");
    editor.window.menu().menu().Hide();
    editor.wait(400);
    const auto colors = part<xaml::Controls::ComboBox>(content, L"Colors");
    colors.IsDropDownOpen(true);
    saveLayer(L"08 color modes");
    colors.IsDropDownOpen(false);
    editor.wait(400);
    editor.window.model().set(Setting::Colors, static_cast<int>(snip::recorder::ColorMode::Monochrome));
    save(L"08 black and white");
    editor.window.run(Command::Undo);

    xaml::Controls::ToolTip tip;
    tip.Content(winrt::box_value(L"Save (Ctrl+S)"));
    xaml::Controls::ToolTipService::SetToolTip(part<xaml::FrameworkElement>(content, L"Save"), tip);
    tip.IsOpen(true);
    saveLayer(L"15 tip");
    tip.IsOpen(false);
    editor.wait(400);
    const auto delay = part<xaml::Controls::TextBox>(content, L"Delay");
    delay.Focus(xaml::FocusState::Pointer);
    delay.SelectAll();
    delay.ContextFlyout().ShowAt(delay);
    saveLayer(L"16 menu of the time");
    delay.ContextFlyout().Hide();
    editor.wait(400);
    editor.window.picture().focus();

    editor.window.press(VirtualKey::Delete, false, false);
    editor.window.run(Command::Save);
    editor.wait(1500);
    save(L"09 saving");
    answer(What::GifSaved);
    save(L"10 saved");
    editor.window.run(Command::CopyGif);
    editor.wait(1200);
    answer(What::GifCopied);
    save(L"11 copied");
    editor.window.press(VirtualKey::Delete, false, false);
    editor.window.run(Command::Save);
    editor.wait(1500);
    answer(What::GifNotSaved, snip::SaveFailure::DiskFull);
    save(L"12 not saved");
    editor.window.close();
    saveLayer(L"13 question");
    SetWindowPos(window.window(), nullptr, 0, 0, 640, 560, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    save(L"14 narrow");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const auto isGiven = [&](const wchar_t* word) {
        return std::any_of(argv + 1, argv + argc, [&](const wchar_t* given) { return std::wcscmp(given, word) == 0; });
    };
    try {
        if (isGiven(L"long") || isGiven(L"large")) {
            isGiven(L"long") ? measureLong() : measureLarge();
            return 0;
        }
        const snip::controls::Controls controls;
        const int textPercent = isGiven(L"pictures") && argc > 5 ? static_cast<int>(std::wcstol(argv[5], nullptr, 10)) : 100;
        Editor editor(record(640, 360, 24, std::make_unique<HeapBlocks>()), textPercent);
        if (isGiven(L"parts")) {
            showParts(editor);
        } else if (argc >= 4 && isGiven(L"pictures")) {
            savePictures(editor, argv[2], argv[3], argc > 4 ? std::wcstod(argv[4], nullptr) : 1, textPercent);
        } else {
            std::fputs("EditGif parts | long | large | pictures <folder> light|dark [scale]\n", stderr);
            return 2;
        }
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
