// The real window for drawing, with Windows' own ink, which never reaches the screen here. What a
// person would draw is put there as strokes. Its registry place is its own and is removed again.

#include "Check.h"
#include "KeysAndPresses.h"
#include "OnWindows.h"
#include "controls/Parts.h"
#include "draw/DrawWindow.h"
#include "files/Png.h"
#include "ui/Sample.h"

#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Xaml.Automation.Provider.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <new>
#include <vector>

using namespace snip;
using namespace snip::controls;
using namespace snip::draw;
using Command = DrawWindow::Command;
using link::Message;
using What = Message::What;
using winrt::Windows::UI::Input::Inking::InkDrawingAttributes;
using winrt::Windows::UI::Input::Inking::InkPoint;
using winrt::Windows::UI::Input::Inking::InkStroke;
using winrt::Windows::UI::Input::Inking::InkStrokeBuilder;

namespace {

constexpr winrt::Windows::UI::Color Red{255, 255, 0, 0};
constexpr winrt::Windows::UI::Color Yellow{255, 255, 255, 0};

// A straight line from left to right.
Strokes line(float y, winrt::Windows::UI::Color color = Red, bool isHighlighter = false, float from = 20, float to = 180) {
    InkDrawingAttributes how;
    how.Color(color);
    how.Size({10, 10});
    how.IgnorePressure(true);
    how.DrawAsHighlighter(isHighlighter);
    InkStrokeBuilder builder;
    builder.SetDefaultDrawingAttributes(how);
    const auto points = winrt::single_threaded_vector<InkPoint>();
    for (int i = 0; i <= 10; ++i) {
        points.Append(InkPoint({from + (to - from) * static_cast<float>(i) / 10, y}, 0.5f));
    }
    return winrt::single_threaded_vector<InkStroke>(
        {builder.CreateStrokeFromInkPoints(points, winrt::Windows::Foundation::Numerics::float3x2::identity())});
}

std::uint32_t pixel(const Image& image, std::uint32_t x, std::uint32_t y) {
    std::uint32_t value = 0;
    std::memcpy(&value, image.row(y).data() + x * Image::BytesPerPixel, sizeof value);
    return value;
}

Image plain(std::uint32_t width, std::uint32_t height, std::uint32_t color) {
    Image image(width, height);
    auto* const pixels = reinterpret_cast<std::uint32_t*>(image.pixels().data());
    std::fill_n(pixels, std::size_t{width} * height, color);
    return image;
}

Image withLine(const Image& picture, const Strokes& strokes, const Rect& crop) {
    const InkStroke stroke = *begin(strokes);
    return SheetPainter(picture).drawn([&](StrokeNumber) { return stroke; }, {.marks = {0u}, .crop = crop});
}

struct Tested {
    explicit Tested(Image picture = plain(200, 100, 0xFFFFFFFF), link::Message::Saved saved = {L"D:\\Work\\a.png", 5})
        : window({.picture = std::move(picture),
                  .snip = 7,
                  .saved = saved,
                  .registry = key.name(),
                  .isUnseen = true,
                  .write = [this](const Image& image) -> DrawLife::Written {
                      if (hasNoMemory) {
                          throw std::bad_alloc();
                      }
                      if (isFull) {
                          return SaveFailure::DiskFull;
                      }
                      written.push_back(image);
                      return L"new.png";
                  },
                  .remove = [](const std::wstring&) {},
                  .isAppThere = [] { return true; },
                  .send =
                      [this](const Message& message) {
                          sent.push_back(message);
                          return true;
                      },
                  .startApp = [] {},
                  .choosePlace = [this](HWND, const std::wstring&) { return chosen; }}) {
        window.window().show();
        handle();
    }
    void handle() {
        for (int i = 0; i < 5; ++i) {
            window.window().step(10);
        }
    }
    [[nodiscard]] std::wstring title() const {
        wchar_t words[256]{};
        GetWindowTextW(const_cast<DrawWindow&>(window).window().window(), words, 256);
        return words;
    }

    test::OwnKey key{L"Draw"};
    bool isFull = false;
    bool hasNoMemory = false;
    std::vector<Image> written;
    std::vector<Message> sent;
    std::optional<std::wstring> chosen;
    DrawWindow window;
};

void drawsIntoThePicture() {
    const Image white = plain(200, 100, 0xFFFFFFFF);
    const Image drawn = withLine(white, line(50), {0, 0, 200, 100});
    CHECK(pixel(drawn, 100, 50) == 0xFFFF0000 && pixel(drawn, 100, 20) == 0xFFFFFFFF && pixel(drawn, 5, 50) == 0xFFFFFFFF);
    // Only the part that stays, and everything on it still in its place
    const Image part = withLine(white, line(50), {90, 40, 150, 95});
    CHECK(part.width() == 60 && part.height() == 55);
    CHECK(pixel(part, 10, 10) == 0xFFFF0000 && pixel(part, 10, 40) == 0xFFFFFFFF);

    // What is written under the highlighter can still be read.
    const Image black = withLine(plain(200, 100, 0xFF000000), line(50, Yellow, true), {0, 0, 200, 100});
    const std::uint32_t under = pixel(black, 100, 50);
    std::printf("yellow highlighter over black: #%06X, over white: #%06X\n", under & 0xFFFFFF,
                pixel(withLine(white, line(50, Yellow, true), {0, 0, 200, 100}), 100, 50) & 0xFFFFFF);
    CHECK((under >> 16 & 0xFF) < 0x80);

    // Outside a freeform snip it stays see-through, and half see-through at the edge.
    Image shape = plain(200, 100, 0x00000000);
    std::uint32_t edge = 0x80204060;
    std::memcpy(shape.pixels().data() + 3 * Image::BytesPerPixel, &edge, sizeof edge);
    const Image freeform = withLine(shape, line(50), {0, 0, 200, 100});
    CHECK(pixel(freeform, 100, 50) == 0xFFFF0000 && pixel(freeform, 100, 10) == 0);
    CHECK(pixel(freeform, 3, 0) >> 24 == 0x80 && (pixel(freeform, 3, 0) >> 8 & 0xFF) - 0x3F <= 2);
}

void takesTheKeysAtOnce() {
    Tested tested;
    const auto focused = [&] {
        const auto here = tested.window.window().root().XamlRoot();
        const auto element = here ? xaml::Input::FocusManager::GetFocusedElement(here) : nullptr;
        const auto part = element ? element.try_as<xaml::FrameworkElement>() : nullptr;
        return part ? part.Name() : winrt::hstring();
    };
    CHECK(test::waitFor([&] { return focused() == L"Room"; }, [&] { tested.handle(); return true; }));
}

// Until its tools have come, which takes Windows a moment.
void waitForTools(Tested& tested) {
    const auto tools = controls::findInside<xaml::Controls::InkToolbar>(tested.window.window().root());
    CHECK(test::waitFor([&] { return tools.GetToolButton(xaml::Controls::InkToolbarTool::BallpointPen) != nullptr; },
                        [&] {
                            tested.handle();
                            return true;
                        }));
    tested.handle();
}

void hearsItsKeysAfterAClickOnNothing() {
    Tested tested;
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.draw(line(50));
    test::clickOnNothing(window.window().root());
    const auto press = [&](WORD key, std::initializer_list<int> held, auto holds) {
        test::pressKey(window.window().window(), key, held);
        return test::waitFor(holds, [&] {
            tested.handle();
            return true;
        }, 3000);
    };
    CHECK(press('Z', {VK_CONTROL}, [&] { return window.shownStrokes() == 0; }));
    CHECK(press('Y', {VK_CONTROL}, [&] { return window.shownStrokes() == 1; }));
    window.choose(DrawWindow::Tool::Blur);
    window.drag({100, 20}, {180, 80});
    window.drag({120, 40}, {120, 40});
    test::clickOnNothing(window.window().root());
    CHECK(press(VK_DELETE, {}, [&] { return blurredPlaces(window.drawing().now()).empty(); }));
    BYTE none[256]{};
    SetKeyboardState(none);
}

void undoesStrokes() {
    Tested tested;
    DrawWindow& window = tested.window;
    CHECK(!window.isOn(Command::Undo) && !window.isOn(Command::Save) && window.isOn(Command::Copy));
    window.draw(line(20));
    window.draw(line(50));
    window.draw(line(80));
    CHECK(window.shownStrokes() == 3 && window.isOn(Command::Undo) && window.isOn(Command::Save));
    window.rubOut(std::array{StrokeNumber{1}});
    CHECK(window.shownStrokes() == 2 && pixel(window.result(), 100, 50) == 0xFFFFFFFF);
    window.run(Command::Undo);
    CHECK(window.shownStrokes() == 3 && pixel(window.result(), 100, 50) == 0xFFFF0000);
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK(window.shownStrokes() == 1 && pixel(window.result(), 100, 80) == 0xFFFFFFFF);
    window.run(Command::Redo);
    CHECK(window.shownStrokes() == 2 && pixel(window.result(), 100, 50) == 0xFFFF0000);
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK(window.shownStrokes() == 0 && !window.isOn(Command::Undo) && !window.isOn(Command::Save));
}

int redIn(const Image& image, const Rect& area) {
    int red = 0;
    for (int y = area.top; y < area.bottom; ++y) {
        for (int x = area.left; x < area.right; ++x) {
            const std::uint32_t color = pixel(image, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y));
            red += (color >> 16 & 0xFF) > 0xB0 && (color >> 8 & 0xFF) < 0x80 ? 1 : 0;
        }
    }
    return red;
}

// What Narrator says of a tool: its name, what it is, and whether it is chosen.
std::wstring spokenOf(const xaml::Controls::InkToolbarToolButton& tool) {
    using namespace xaml::Automation;
    const auto peer = Peers::FrameworkElementAutomationPeer::CreatePeerForElement(tool);
    const auto toggle = peer.GetPattern(Peers::PatternInterface::Toggle).try_as<Provider::IToggleProvider>();
    const auto item = peer.GetPattern(Peers::PatternInterface::SelectionItem).try_as<Provider::ISelectionItemProvider>();
    return std::wstring(peer.GetName()) + L", " + std::to_wstring(static_cast<int>(peer.GetAutomationControlType())) + L" " +
           std::wstring(peer.GetLocalizedControlType()) + L", toggle " +
           (toggle ? std::to_wstring(static_cast<int>(toggle.ToggleState())) : L"none") + L", item " +
           (item ? std::to_wstring(item.IsSelected() ? 1 : 0) : L"none");
}

void tellsNarratorAboutItsTools() {
    Tested tested;
    waitForTools(tested);
    const auto tools = controls::findInside<xaml::Controls::InkToolbar>(tested.window.window().root());
    const auto pen = tools.GetToolButton(xaml::Controls::InkToolbarTool::BallpointPen);
    tools.ActiveTool(pen);
    const std::wstring chosen = spokenOf(pen);
    tested.window.choose(DrawWindow::Tool::Box);
    const std::wstring other = spokenOf(pen);
    // Ours are the same kind of thing as Windows' own.
    const auto like = [&](const std::wstring& words, const wchar_t* name) { return name + words.substr(words.find(L',')); };
    std::vector<std::wstring> ours;
    for (const auto& child : tools.Children()) {
        ours.push_back(spokenOf(child.as<xaml::Controls::InkToolbarToolButton>()));
    }
    CHECK(chosen != other && (ours == std::vector<std::wstring>{like(other, L"Arrow"), like(chosen, L"Box"), like(other, L"Text"), like(other, L"Blur")}));
}

// With larger text in Windows the words beside the icons would be cut off otherwise.
void hasRoomForLargerWords() {
    Tested tested;
    waitForTools(tested);
    const auto content = tested.window.window().root().as<xaml::Controls::Panel>().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto bar = controls::part<xaml::Controls::CommandBar>(content, L"Results");
    const auto becomes = [&](int textPercent, double height) {
        controls::fitToWords(bar, textPercent);
        return test::waitFor([&] { return bar.ActualHeight() == height; }, [&] {
            tested.handle();
            return true;
        }, 5000);
    };
    CHECK(becomes(100, 40) && becomes(225, 60) && becomes(100, 40));
}

void drawsArrowsAndBoxes() {
    Tested tested;
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Arrow);
    window.drag({20, 50}, {150, 50});
    Image result = window.result();
    CHECK(redIn(result, {20, 48, 150, 52}) > 450 && redIn(result, {0, 0, 15, 100}) == 0 && redIn(result, {155, 0, 200, 100}) == 0);
    CHECK(redIn(result, {130, 40, 145, 47}) > 10 && redIn(result, {130, 53, 145, 60}) > 10 && redIn(result, {20, 40, 120, 47}) == 0);  // its head
    window.drag({20, 50}, {21, 51});  // only a click
    CHECK(window.shownStrokes() == 1);
    window.run(Command::Undo);
    window.choose(DrawWindow::Tool::Box);
    window.drag({180, 80}, {100, 20});
    result = window.result();
    CHECK(redIn(result, {98, 18, 182, 22}) > 300 && redIn(result, {98, 78, 182, 82}) > 300 && redIn(result, {105, 25, 175, 75}) == 0);
    CHECK(redIn(result, {98, 18, 100, 20}) == 4);  // with a sharp corner
    window.run(Command::Undo);
    window.drag({20, 20}, {50, 30}, true);
    CHECK(redIn(window.result(), {18, 48, 52, 52}) > 100);  // as high as it is wide
    window.rubOut(std::array{static_cast<StrokeNumber>(std::get<StrokeNumber>(window.drawing().now().marks[0]))});
    CHECK(window.shownStrokes() == 0);
}

void writesWords() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Text);
    window.drag({50, 60}, {50, 60});
    CHECK(window.drawing().now().marks.empty() && !window.isOn(Command::Undo));
    window.type(L"Look here");
    CHECK(window.isOn(Command::Save));
    window.drag({300, 150}, {300, 150});  // a click elsewhere says that it is done
    CHECK(window.drawing().now().marks.size() == 1);
    const Words first = std::get<Words>(window.drawing().now().marks[0]);
    CHECK(first.text == L"Look here" && first.at.x == 50 && (first.color >> 16) > 0xE0 && (first.color & 0xFFFF) < 0x3000);  // red
    const int written = redIn(window.result(), {50, 40, 200, 90});
    CHECK(written > 100 && redIn(window.result(), {0, 0, 45, 200}) == 0);

    // The next click begins new ones, and what is left empty is nothing.
    window.drag({300, 150}, {300, 150});
    window.type(L" \r ");
    window.run(Command::Undo);
    CHECK(window.drawing().now().marks.empty() && window.isOn(Command::Redo));
    window.run(Command::Redo);

    // Moved, and changed.
    window.drag({60, 60}, {160, 110});
    const Words moved = std::get<Words>(window.drawing().now().marks[0]);
    CHECK(moved.at.x == 150 && moved.at.y == first.at.y + 50 && moved.text == first.text);
    CHECK(redIn(window.result(), {50, 40, 145, 90}) == 0);
    window.drag({170, 110}, {170, 110});
    window.type(L"Two\rlines");
    window.run(Command::Save);  // also takes what is still being written
    CHECK(tested.written.size() == 1 && redIn(tested.written[0], {150, moved.at.y + 32, 250, moved.at.y + 64}) > 30);
    CHECK(std::get<Words>(window.drawing().now().marks[0]).text == L"Two\nlines");
    window.rubOutAt({160, 110}, false);
    CHECK(window.drawing().now().marks.empty());

    window.drag({50, 60}, {50, 60});
    window.type(L"Not saved");
    CHECK(SendMessageW(window.window().window(), WM_QUERYENDSESSION, 0, 0) == FALSE);  // Windows waits for these too
}

void showsTwoThatLookTheSame() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Text);
    for (const int x : {50, 200}) {
        window.drag({x, 60}, {x, 60});
        window.type(L"same");
        window.drag({300, 150}, {300, 150});
    }
    // Both are pushed into the corner, where they lie exactly on top of each other.
    for (const int x : {60, 210}) {
        window.drag({x, 60}, {5000, 5000});
    }
    const auto& marks = window.drawing().now().marks;
    CHECK(marks.size() == 2 && marks[0] == marks[1] && window.shownWords() == 2);
    window.drag({50, 60}, {50, 60});
    window.type(L"another");
    window.drag({300, 100}, {300, 100});
    CHECK(window.shownWords() == 3);
    window.run(Command::Undo);
    window.run(Command::Undo);
    window.run(Command::Redo);
    CHECK(window.drawing().now().marks.size() == 2 && window.shownWords() == 2);
}

void blursForGood() {
    Tested tested(ui::samplePage(400, 200));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.draw(line(50, Red, false, 20, 380));
    window.draw(line(150));
    window.choose(DrawWindow::Tool::Text);
    window.drag({120, 60}, {120, 60});
    window.type(L"Hidden");
    window.choose(DrawWindow::Tool::Blur);
    window.drag({100, 20}, {300, 100});
    Image result = window.result();
    CHECK(redIn(result, {100, 20, 300, 100}) == 0);  // the line and the words under it are hidden
    CHECK(redIn(result, {20, 45, 100, 55}) > 700 && redIn(result, {300, 45, 380, 55}) > 700);  // and go on beside it
    CHECK(window.shownStrokes() == 1);  // the other one is part of the ground now
    window.draw(line(80, Red, false, 20, 380));
    CHECK(redIn(window.result(), {100, 75, 300, 85}) > 1700);  // what is drawn later lies on it

    // It can be taken away by itself.
    window.drag({200, 60}, {200, 60});
    CHECK((window.chosenBlurPlace() == Rect{100, 20, 300, 100}));
    PostMessageW(window.window().window(), WM_NULL, 0, 0);
    window.drag({10, 190}, {10, 190});
    CHECK(window.chosenBlurPlace().empty());
    window.rubOutAt({200, 40}, false);  // rubbing over it isn't enough
    window.rubOutAt({200, 78}, false);  // Windows' own eraser takes that line
    CHECK(window.drawing().now().marks.size() == 5);
    window.rubOutAt({200, 78}, true);  // but not with a click, and then only the line on top goes
    CHECK(window.drawing().now().marks.size() == 4 && window.shownStrokes() == 1 && redIn(window.result(), {100, 20, 300, 100}) == 0);
    window.run(Command::Undo);
    window.rubOutAt({200, 40}, true);
    CHECK(window.drawing().now().marks.size() == 4 && redIn(window.result(), {100, 45, 300, 55}) > 1500 && window.shownStrokes() == 3);
    window.run(Command::Undo);
    window.rubOutAt({40, 50}, true);  // the line that goes on beside it
    CHECK(window.drawing().now().marks.size() == 4 && redIn(window.result(), {20, 45, 100, 55}) == 0);
}

void survivesAnUndoInTheMiddle() {
    // Ctrl+Z while the mouse holds a mark that is gone then.
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Text);
    window.drag({50, 60}, {50, 60});
    window.type(L"Held");
    window.run(Command::Copy);
    CHECK(window.drawing().now().marks.size() == 1);
    window.hold({60, 60});
    window.run(Command::Undo);
    window.moveHeld({100, 100});
    window.release();
    CHECK(window.drawing().now().marks.empty());
    window.choose(DrawWindow::Tool::Blur);
    window.drag({100, 20}, {300, 100});
    window.hold({200, 60});
    window.run(Command::Undo);
    window.release();
    CHECK(window.chosenBlurPlace().empty() && window.drawing().now().marks.empty());
}

void oneTouchTakesOneThing() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Text);
    window.drag({120, 60}, {120, 60});
    window.type(L"Hidden");
    window.choose(DrawWindow::Tool::Blur);
    window.drag({100, 20}, {300, 100});
    window.rubOutAt({140, 60}, true);
    window.rubOutAt({141, 60}, false);  // the same touch goes on
    CHECK(window.drawing().now().marks.size() == 1 && std::holds_alternative<Words>(window.drawing().now().marks[0]));
    window.rubOutAt({141, 60}, true);
    CHECK(window.drawing().now().marks.empty());
}

void writesALotAndAtTheEdge() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Text);
    window.drag({50, 60}, {50, 60});
    std::wstring log;
    for (int i = 0; i < 2000; ++i) {
        log += L"line " + std::to_wstring(i) + L"\r";
    }
    window.type(log);
    window.choose(DrawWindow::Tool::Arrow);
    CHECK(window.drawing().now().marks.size() == 1 && redIn(window.result(), {50, 150, 400, 200}) > 50);
    window.run(Command::Undo);
    window.run(Command::Redo);
    window.run(Command::Undo);

    // Words can't be pushed out of reach.
    window.choose(DrawWindow::Tool::Text);
    window.drag({50, 60}, {50, 60});
    window.type(L"jump");
    window.drag({390, 190}, {390, 190});
    window.drag({60, 60}, {5000, 5000});
    CHECK(redIn(window.result(), {0, 0, 400, 200}) > 5);

    // What was emptied is a change too, and what was only opened is none.
    window.run(Command::Undo);
    window.run(Command::Save);
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\a.png", 6}}) && !window.isOn(Command::Save));
    window.drag({60, 60}, {60, 60});
    CHECK(!window.isOn(Command::Save));
    window.type(L"");
    CHECK(window.isOn(Command::Save));
    window.run(Command::Save);
    CHECK(window.drawing().now().marks.empty());
}

void showsAndSavesTheSameWords() {
    // A j reaches to the left of its own place.
    const Rect whole{0, 0, 300, 160};
    const Words words{.at = {40, 10}, .text = L"just\njoin", .color = 0xE61B1B, .size = 48};
    const Image white = plain(300, 160, 0xFFFFFFFF);
    SheetPainter painter(white);
    const Image saved = painter.drawn({}, {.marks = {words}, .crop = whole});
    const WrittenWords shown = painter.written(words);
    CHECK(shown.place.left < 40 && redIn(saved, {30, 0, 40, 160}) > 0);
    int others = 0;
    for (int y = 0; y < 160; ++y) {
        for (int x = 0; x < 300; ++x) {
            const bool isInside = shown.place.contains({x, y});
            const bool isShown = isInside && (pixel(shown.picture, static_cast<std::uint32_t>(x - shown.place.left), static_cast<std::uint32_t>(y - shown.place.top)) >> 24) > 0x80;
            const bool isSaved = (pixel(saved, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y)) & 0xFF) < 0x80;
            others += isShown != isSaved ? 1 : 0;
        }
    }
    CHECK(others < 40);  // half covered pixels can fall on either side
    CHECK(painter.written({.at = {500, 10}, .text = L"away", .color = 0, .size = 20}).place.empty());
}

void leavesTheToolsOutIfAsked() {
    test::OwnKey key{L"Plain"};
    DrawWindow window({.picture = plain(50, 50, 0xFFFFFFFF),
                       .snip = 1,
                       .saved = {},
                       .registry = key.name(),
                       .hasTools = false,
                       .isUnseen = true,
                       .write = {},
                       .remove = {},
                       .isAppThere = [] { return true; },
                       .send = [](const Message&) { return true; },
                       .startApp = {}});
    window.window().show();
    for (int i = 0; i < 30; ++i) {
        window.window().step(10);
    }
    const auto tools = controls::findInside<xaml::Controls::InkToolbar>(window.window().root());
    CHECK(tools && tools.Children().Size() == 0);
}

void crops() {
    Tested tested;
    DrawWindow& window = tested.window;
    window.draw(line(50));
    window.run(Command::Crop);
    CHECK(!window.isOn(Command::Undo) && !window.isOn(Command::Save) && window.isOn(Command::Done));
    window.dragCrop(CropGrip::TopLeft, 50, 30);
    // Narrator calls it the area to crop, but only as long as it is.
    const auto name = [&] {
        const auto room = controls::findInside<controls::xaml::Controls::ScrollViewer>(window.window().root());
        return controls::xaml::Automation::AutomationProperties::GetName(room);
    };
    CHECK(!name().empty());
    window.run(Command::Cancel);
    CHECK(name().empty());
    CHECK((window.drawing().now().crop == Rect{0, 0, 200, 100}));
    window.run(Command::Crop);
    window.dragCrop(CropGrip::TopLeft, 50, 30);
    window.run(Command::Done);
    CHECK((window.drawing().now().crop == Rect{50, 30, 200, 100}));
    const Image result = window.result();
    CHECK(result.width() == 150 && result.height() == 70 && pixel(result, 50, 20) == 0xFFFF0000);
    window.run(Command::Crop);  // it can also get larger again
    window.dragCrop(CropGrip::TopLeft, -500, -500);
    window.run(Command::Done);
    CHECK((window.drawing().now().crop == Rect{0, 0, 200, 100}));
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK((window.drawing().now().crop == Rect{0, 0, 200, 100}) && window.shownStrokes() == 1);
    tested.handle();
}

void savesAndCloses() {
    Tested tested;
    DrawWindow& window = tested.window;
    CHECK(tested.title() == L"a.png");
    window.draw(line(50));
    window.run(Command::Save);
    CHECK(tested.sent.size() == 1 && tested.sent[0].isSnip && tested.sent[0].recording == 7);
    CHECK(tested.written.size() == 1 && pixel(tested.written[0], 100, 50) == 0xFFFF0000);
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\b.png", 6}}));
    CHECK(tested.title() == L"b.png" && !window.isOn(Command::Save));
    window.run(Command::SaveAs);
    CHECK(tested.sent.size() == 1 && window.isOn(Command::SaveAs));  // nothing was chosen
    tested.chosen = L"D:\\Work\\c.png";
    window.run(Command::SaveAs);
    CHECK(tested.sent.size() == 2 && tested.sent[1].target == L"D:\\Work\\c.png");
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\c.png", 7}}));
    CHECK(tested.title() == L"c.png");
    tested.sent.pop_back();
    tested.written.pop_back();

    window.draw(line(80));
    PostMessageW(window.window().window(), WM_CLOSE, 0, 0);
    tested.handle();
    CHECK(tested.sent.size() == 1 && window.window().step(0));  // it asks first
    tested.hasNoMemory = true;
    window.run(Command::Save);
    CHECK(window.life().problem() && !window.life().problem()->why && window.life().hasUnsaved());
    tested.hasNoMemory = false;
    // Windows waits for as long as the drawing would be lost.
    CHECK(SendMessageW(window.window().window(), WM_QUERYENDSESSION, 0, 0) == FALSE);
    tested.handle();
    window.answer(DrawLife::Answer::Cancel);
    tested.isFull = true;
    window.answer(DrawLife::Answer::Save);
    CHECK(window.life().problem()->why == SaveFailure::DiskFull && tested.sent.size() == 1);
    tested.isFull = false;
    window.run(Command::Save);
    CHECK(!window.life().problem() && tested.sent.size() == 2);
}

void remembersThePen(const std::wstring& place) {
    const auto make = [&] {
        return std::make_unique<DrawWindow>(DrawWindow::Setup{.picture = plain(100, 100, 0xFFFFFFFF),
                                                              .snip = 1,
                                                              .saved = {},
                                                              .registry = place,
                                                              .isUnseen = true,
                                                              .write = {},
                                                              .remove = {},
                                                              .isAppThere = [] { return true; },
                                                              .send = [](const Message&) { return true; },
                                                              .startApp = {}});
    };
    const auto openAndClose = [&](bool atOnce, const std::function<void(const xaml::Controls::InkToolbar& tools)>& meanwhile = {}) {
        const auto window = make();
        for (int i = 0; !atOnce && i < 30; ++i) {
            window->window().show();
            window->window().step(10);
        }
        if (meanwhile) {
            meanwhile(controls::findInside<xaml::Controls::InkToolbar>(window->window().root()));
        }
        PostMessageW(window->window().window(), WM_CLOSE, 0, 0);
        window->run();  // nothing has changed, so it just ends
    };
    openAndClose(false);
    CHECK(readUserNumber(place.c_str(), L"PenWidth") && readUserNumber(place.c_str(), L"Tool"));
    CHECK(!readUserNumber(place.c_str(), L"PenInk") && !readUserNumber(place.c_str(), L"ArrowInk"));  // nobody has chosen one
    // Earlier versions stored the place in the list of colors.
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"HighlighterColor", 3);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"PenWidth", 9);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"PenColor", 100000);  // there is no such color
    openAndClose(true);  // perhaps before the pens are there, and then nothing may be written
    CHECK(readUserNumber(place.c_str(), L"HighlighterColor") == 3u);
    openAndClose(false);
    const auto pen = [](const xaml::Controls::InkToolbar& tools, xaml::Controls::InkToolbarTool tool) {
        return tools.GetToolButton(tool).as<xaml::Controls::InkToolbarPenButton>();
    };
    using xaml::Controls::InkToolbarTool;
    openAndClose(false, [&](const auto& tools) {
        // The menus are there from the start. In high contrast only what is chosen in them counts.
        CHECK(xaml::Controls::Primitives::FlyoutBase::GetAttachedFlyout(pen(tools, InkToolbarTool::BallpointPen)) != nullptr);
        CHECK(xaml::Controls::Primitives::FlyoutBase::GetAttachedFlyout(tools.Children().GetAt(0).template as<xaml::FrameworkElement>()) != nullptr);
        CHECK(pen(tools, InkToolbarTool::Highlighter).SelectedBrushIndex() == 3 && pen(tools, InkToolbarTool::BallpointPen).SelectedStrokeWidth() == 9);
        pen(tools, InkToolbarTool::BallpointPen).SelectedBrushIndex(5);
    });
    // The color itself, wherever it stands in the list the next time
    const auto chosen = readUserNumber(place.c_str(), L"PenInk");
    CHECK(chosen.has_value() && !readUserNumber(place.c_str(), L"HighlighterInk"));
    openAndClose(false, [&](const auto& tools) { CHECK(pen(tools, InkToolbarTool::BallpointPen).SelectedBrushIndex() == 5); });
    CHECK(readUserNumber(place.c_str(), L"PenInk") == chosen);
}

void saysHowQuickItIs() {
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
    for (const auto& [width, height] : {std::pair{1920u, 1080u}, std::pair{3840u, 2160u}}) {
        const Image page = ui::samplePage(width, height);
        const auto start = Clock::now();
        const Image drawn = withLine(page, line(50), {0, 0, static_cast<int>(width), static_cast<int>(height)});
        const double inked = ms(start);
        const auto size = files::toPng(drawn).size();
        std::printf("%u x %u: drawn after %.0f ms, packed after %.0f ms, %zu KB\n", width, height, inked, ms(start), size / 1024);
    }
}

}  // namespace

int main() {
    try {
        const Controls controls;
        const auto start = std::chrono::steady_clock::now();
        {
            const Tested first;
            std::printf("window ready after %lld ms\n",
                        static_cast<long long>((std::chrono::steady_clock::now() - start) / std::chrono::milliseconds(1)));
        }
        drawsIntoThePicture();
        takesTheKeysAtOnce();
        hearsItsKeysAfterAClickOnNothing();
        undoesStrokes();
        tellsNarratorAboutItsTools();
        hasRoomForLargerWords();
        drawsArrowsAndBoxes();
        writesWords();
        showsTwoThatLookTheSame();
        blursForGood();
        survivesAnUndoInTheMiddle();
        oneTouchTakesOneThing();
        writesALotAndAtTheEdge();
        showsAndSavesTheSameWords();
        leavesTheToolsOutIfAsked();
        crops();
        savesAndCloses();
        remembersThePen(test::OwnKey(L"Pen").name());
        saysHowQuickItIs();
        Controls::endProcess(snip::test::checkResult());
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
}
