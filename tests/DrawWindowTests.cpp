// The real window for drawing, with Windows' own ink, which never reaches the screen here. What a
// person would draw with a pen is put there as strokes. Its registry place is its own and is removed again.

#include "Check.h"
#include "KeysAndPresses.h"
#include "OnWindows.h"
#include "controls/Parts.h"
#include "draw/DrawWindow.h"
#include "files/Png.h"
#include "marks/InkStrokes.h"
#include "ui/Sample.h"

#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Xaml.Automation.Provider.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <new>
#include <string_view>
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
    return SheetPainter(picture).drawn({.pieces = {marks::markOf(*begin(strokes))}, .crop = crop});
}

std::size_t strokesOn(const DrawWindow& window) { return marksOn(window.drawing().now()).size(); }
const std::vector<Piece>& pieces(const DrawWindow& window) { return window.drawing().now().pieces; }
// The mark in that place, counted from the back
const marks::Mark& markAt(const DrawWindow& window, std::size_t i) { return std::get<marks::Mark>(pieces(window).at(i)); }
marks::Words wordsAt(const DrawWindow& window, std::size_t i) { return std::get<marks::Words>(markAt(window, i).what); }

xaml::FrameworkElement contentOf(DrawWindow& window) {
    return window.window().root().as<xaml::Controls::Panel>().Children().GetAt(0).as<xaml::FrameworkElement>();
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
    bool until(const std::function<bool()>& holds) {
        return test::waitFor(holds, [this] { handle(); return true; }, 5000);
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
    CHECK(press('Z', {VK_CONTROL}, [&] { return strokesOn(window) == 0; }));
    CHECK(press('Y', {VK_CONTROL}, [&] { return strokesOn(window) == 1; }));
    window.choose(DrawWindow::Tool::Blur);
    window.drag({100, 20}, {180, 80});
    window.drag({120, 40}, {120, 40});
    test::clickOnNothing(window.window().root());
    CHECK(press(VK_DELETE, {}, [&] { return blurredPlaces(pieces(window)).empty(); }));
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
    CHECK(strokesOn(window) == 3 && window.isOn(Command::Undo) && window.isOn(Command::Save));
    window.rubOutAt({100, 50}, true);
    CHECK(strokesOn(window) == 2 && pixel(window.result(), 100, 50) == 0xFFFFFFFF);
    window.run(Command::Undo);
    CHECK(strokesOn(window) == 3 && pixel(window.result(), 100, 50) == 0xFFFF0000);
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK(strokesOn(window) == 1 && pixel(window.result(), 100, 80) == 0xFFFFFFFF);
    window.run(Command::Redo);
    CHECK(strokesOn(window) == 2 && pixel(window.result(), 100, 50) == 0xFFFF0000);
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK(strokesOn(window) == 0 && !window.isOn(Command::Undo) && !window.isOn(Command::Save));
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
    CHECK(chosen != other && (ours == std::vector<std::wstring>{like(other, L"Choose"), like(other, L"Arrow"), like(chosen, L"Box"), like(other, L"Text"), like(other, L"Blur")}));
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

// Windows cuts off what has no room between the two groups of buttons.
void showsEveryToolInANarrowWindow() {
    Tested tested;
    waitForTools(tested);
    const HWND window = tested.window.window().window();
    const auto content = tested.window.window().root().as<xaml::Controls::Panel>().Children().GetAt(0).as<xaml::FrameworkElement>();
    const auto tools = controls::findInside<xaml::Controls::InkToolbar>(content);
    const auto results = controls::part<xaml::Controls::CommandBar>(content, L"Results");
    const auto leftOf = [&](const xaml::FrameworkElement& part) { return part.TransformToVisual(content).TransformPoint({0, 0}).X; };
    for (const int width : {1000, 800}) {
        SetWindowPos(window, nullptr, 0, 0, MulDiv(width, static_cast<int>(GetDpiForWindow(window)), 96), 600, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        CHECK(test::waitFor(
            [&] {
                return content.ActualWidth() < width && content.ActualWidth() > width - 40 && leftOf(tools) >= 3 * 48 &&
                       leftOf(tools) + tools.ActualWidth() <= leftOf(results) + 1 && leftOf(results) + results.ActualWidth() <= content.ActualWidth() + 1;
            },
            [&] {
                tested.handle();
                return true;
            },
            5000));
    }
    // Longer words than there is room for go, and the icons stay.
    results.PrimaryCommands().GetAt(0).as<xaml::Controls::AppBarButton>().Label(L"As in a language that needs far more letters for the same thing");
    SetWindowPos(window, nullptr, 0, 0, MulDiv(820, static_cast<int>(GetDpiForWindow(window)), 96), 600, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    using xaml::Controls::CommandBarDefaultLabelPosition;
    const auto stand = [&](CommandBarDefaultLabelPosition where) { return tested.until([&] { return results.DefaultLabelPosition() == where; }); };
    CHECK(stand(CommandBarDefaultLabelPosition::Collapsed));

    // While a snip is cropped the row is hidden, and nobody knows how wide it is.
    const auto first = results.PrimaryCommands().GetAt(0).as<xaml::Controls::AppBarButton>();
    const winrt::hstring longer = first.Label();
    first.Label(L"Copy");
    tested.window.run(Command::Crop);
    tested.window.run(Command::Cancel);
    CHECK(stand(CommandBarDefaultLabelPosition::Right));
    tested.window.run(Command::Crop);
    first.Label(longer);
    tested.handle();
    tested.window.run(Command::Cancel);
    CHECK(stand(CommandBarDefaultLabelPosition::Collapsed));
}

// Marks and their handles reach out of the picture, and can be taken there.
void hearsThePointerAllAround() {
    using xaml::Media::VisualTreeHelper;
    Tested tested;
    waitForTools(tested);
    DrawWindow& window = tested.window;
    const auto content = contentOf(window);
    const auto picture = controls::part<xaml::Controls::Image>(content, L"Picture");
    const auto isInFront = [&](const winrt::Windows::Foundation::Point& at, std::wstring_view name) {
        return tested.until([&] {
            const auto all = VisualTreeHelper::FindElementsInHostCoordinates(picture.TransformToVisual(nullptr).TransformPoint(at), content);
            const auto top = begin(all) == end(all) ? nullptr : (*begin(all)).try_as<xaml::FrameworkElement>();
            return top && top.Name() == name;
        });
    };
    window.choose(DrawWindow::Tool::Choose);
    CHECK(isInFront({100, 50}, L"Making") && isInFront({-10, 50}, L"Beside") && isInFront({210, 110}, L"Beside"));
    window.run(Command::Crop);
    window.dragCrop(CropGrip::TopLeft, 50, 30);
    window.run(Command::Done);
    CHECK(isInFront({100, 50}, L"Making") && isInFront({40, 50}, L"Beside") && isInFront({-10, 20}, L"Beside"));

    // An arrow can come in from there, and what stays out there is nothing.
    window.choose(DrawWindow::Tool::Arrow);
    window.drag({30, 20}, {10, 10});
    CHECK(pieces(window).empty());
    window.drag({30, 20}, {150, 60});
    CHECK(pieces(window).size() == 1);

    // With a pen of Windows it is as if nothing of ours was there.
    const auto tools = controls::findInside<xaml::Controls::InkToolbar>(content);
    tools.ActiveTool(tools.GetToolButton(xaml::Controls::InkToolbarTool::BallpointPen));
    CHECK(tested.until([&] { return !controls::part<xaml::Controls::Canvas>(content, L"Beside").Background(); }));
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
    CHECK(strokesOn(window) == 1);
    window.run(Command::Undo);
    window.choose(DrawWindow::Tool::Box);
    window.drag({180, 80}, {100, 20});
    result = window.result();
    CHECK(redIn(result, {98, 18, 182, 22}) > 300 && redIn(result, {98, 78, 182, 82}) > 300 && redIn(result, {105, 25, 175, 75}) == 0);
    CHECK(redIn(result, {98, 18, 100, 20}) == 4);  // with a sharp corner
    window.run(Command::Undo);
    window.drag({20, 20}, {50, 30}, true);
    CHECK(redIn(window.result(), {18, 48, 52, 52}) > 100);  // as high as it is wide
    window.rubOutAt({35, 20}, true);
    CHECK(pieces(window).empty());
}

void writesWords() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Text);
    window.drag({50, 60}, {50, 60});
    CHECK(pieces(window).empty() && !window.isOn(Command::Undo));
    window.type(L"Look here");
    CHECK(window.isOn(Command::Save));
    window.drag({300, 150}, {300, 150});  // a click elsewhere says that it is done
    CHECK(pieces(window).size() == 1);
    const marks::Words first = wordsAt(window, 0);
    const std::uint32_t color = markAt(window, 0).style.color;
    CHECK(first.text == L"Look here" && first.at.x == 50 && (color >> 16) > 0xE0 && (color & 0xFFFF) < 0x3000);  // red
    const int written = redIn(window.result(), {50, 40, 200, 90});
    CHECK(written > 100 && redIn(window.result(), {0, 0, 45, 200}) == 0);

    // The next click begins new ones, and what is left empty is nothing.
    window.drag({300, 150}, {300, 150});
    window.type(L" \r ");
    window.run(Command::Undo);
    CHECK(pieces(window).empty() && window.isOn(Command::Redo));
    window.run(Command::Redo);

    // Moved, and changed.
    window.drag({60, 60}, {160, 110});
    const marks::Words moved = wordsAt(window, 0);
    CHECK(moved.at.x == 150 && moved.at.y == first.at.y + 50 && moved.text == first.text);
    CHECK(redIn(window.result(), {50, 40, 145, 90}) == 0);
    window.drag({170, 110}, {170, 110});
    window.type(L"Two\rlines");
    window.run(Command::Save);  // also takes what is still being written
    CHECK(tested.written.size() == 1 && redIn(tested.written[0], {150, moved.at.y + 32, 250, moved.at.y + 64}) > 30);
    CHECK(wordsAt(window, 0).text == L"Two\nlines");
    window.rubOutAt({160, 110}, false);
    CHECK(pieces(window).empty());

    window.drag({50, 60}, {50, 60});
    window.type(L"Not saved");
    CHECK(SendMessageW(window.window().window(), WM_QUERYENDSESSION, 0, 0) == FALSE);  // Windows waits for these too
}

// The box loses the keys to a button, or to the room around the picture.
void deletesNoWordsWhileTheyAreWritten() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Text);
    window.drag({50, 60}, {50, 60});
    window.type(L"Look here");
    window.drag({300, 150}, {300, 150});
    window.drag({60, 60}, {60, 60});  // to change them
    const auto room = controls::part<xaml::Controls::ScrollViewer>(contentOf(window), L"Room");
    CHECK(tested.until([&] { return xaml::Input::FocusManager::GetFocusedElement(room.XamlRoot()).try_as<xaml::Controls::TextBox>() != nullptr; }));
    CHECK(tested.until([&] { return room.Focus(xaml::FocusState::Programmatic) && room.FocusState() != xaml::FocusState::Unfocused; }));
    test::pressKey(window.window().window(), VK_BACK);
    test::pressKey(window.window().window(), VK_DELETE);
    tested.handle();
    CHECK(window.hand().writing() && pieces(window).size() == 1);
    test::pressKey(window.window().window(), VK_ESCAPE);
    CHECK(tested.until([&] { return !window.hand().writing(); }) && wordsAt(window, 0).text == L"Look here");
}

// Windows says a moment later that something was written, and the window can be gone by then.
void closesWhileSomebodyWrites() {
    Tested other;
    {
        Tested tested;
        waitForTools(tested);
        tested.window.choose(DrawWindow::Tool::Text);
        tested.window.drag({50, 60}, {50, 60});
        tested.window.type(L"Not saved");
    }
    for (int i = 0; i < 10; ++i) {
        other.handle();
    }
    CHECK(other.window.window().step(0));
}

void changesWhatIsThere() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.draw(line(150));
    window.choose(DrawWindow::Tool::Box);
    window.drag({50, 30}, {150, 90});
    const marks::Mark box = markAt(window, 1);
    window.choose(DrawWindow::Tool::Choose);
    CHECK(window.hand().chosen() == std::vector{box.id} && window.isOn(Command::Duplicate) && window.isOn(Command::Delete));  // as it was
    window.drag({10, 190}, {10, 190});  // beside everything
    CHECK(window.hand().chosen().empty() && !window.isOn(Command::Duplicate) && !window.isOn(Command::Delete));

    // While it is held the picture is without it, and it is back as it is let go.
    window.hold({100, 30});
    window.moveHeld({200, 60});
    CHECK(window.onScreen().size() == 1 && window.hand().held().size() == 1 && markAt(window, 1) == box);
    window.release();
    CHECK(window.onScreen() == pieces(window) && markAt(window, 1) == marks::moved(box, 100, 30));
    CHECK(redIn(window.result(), {148, 58, 252, 62}) > 300 && redIn(window.result(), {48, 28, 145, 92}) == 0);
    window.drag({250, 120}, {290, 110});  // by its corner
    CHECK((marks::frameOf(markAt(window, 1)) == Rect{150, 60, 290, 110}));

    // A line by hand too
    window.drag({100, 150}, {120, 160});
    CHECK(redIn(window.result(), {40, 158, 200, 162}) > 500 && redIn(window.result(), {20, 140, 200, 150}) == 0);
    window.run(Command::Undo);

    window.drag({150, 80}, {150, 80});
    window.run(Command::Duplicate);
    CHECK(pieces(window).size() == 3 && markAt(window, 2).style == box.style && window.hand().chosen() == std::vector{markAt(window, 2).id});
    window.run(Command::ToBack);
    CHECK((marks::frameOf(markAt(window, 0)) == Rect{162, 72, 302, 122}));
    window.run(Command::ToFront);
    window.run(Command::Delete);
    CHECK(pieces(window).size() == 2 && window.hand().chosen().empty());

    // With another tool only what that one has made stays chosen, so that its menu can change it.
    window.drag({150, 80}, {150, 80});
    window.choose(DrawWindow::Tool::Arrow);
    CHECK(window.hand().chosen().empty());
    window.choose(DrawWindow::Tool::Choose);
    window.drag({150, 80}, {150, 80});
    window.choose(DrawWindow::Tool::Box);
    CHECK(window.hand().chosen().size() == 1);
    const auto pen = controls::findInside<xaml::Controls::InkToolbar>(window.window().root()).ActiveTool().as<xaml::Controls::InkToolbarPenButton>();
    const int before = pen.SelectedBrushIndex();
    for (const double width : {5, 6, 7, 8}) {
        pen.SelectedStrokeWidth(width);
    }
    CHECK(markAt(window, 1).style.width == 8);
    window.run(Command::Undo);  // all of it, and the menu goes with it
    CHECK(markAt(window, 1).style == box.style && pen.SelectedStrokeWidth() == box.style.width);
    pen.SelectedBrushIndex(before == 0 ? 1 : 0);
    CHECK(markAt(window, 1).style.color != box.style.color && markAt(window, 1).style.width == box.style.width);
    window.run(Command::Undo);
    CHECK(markAt(window, 1).style == box.style && pen.SelectedBrushIndex() == before);

    // Cropping hides the frame around it, and nothing is chosen afterwards.
    window.run(Command::Crop);
    CHECK(window.hand().chosen().empty());
    window.run(Command::Cancel);
}

// Several that were chosen together keep what they differ in.
void changesOnlyWhatIsNew() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Arrow);
    const auto pen = controls::findInside<xaml::Controls::InkToolbar>(window.window().root()).ActiveTool().as<xaml::Controls::InkToolbarPenButton>();
    const int red = pen.SelectedBrushIndex();
    const int second = red == 0 ? 1 : 0;
    const int third = red == 2 ? 1 : 2;
    window.drag({20, 30}, {120, 30});
    pen.SelectedStrokeWidth(9);
    window.drag({20, 90}, {120, 90});
    pen.SelectedStrokeWidth(3);
    pen.SelectedBrushIndex(second);
    CHECK(markAt(window, 0).style.width == 9 && markAt(window, 1).style.width == 3 && markAt(window, 0).style.color != markAt(window, 1).style.color);
    window.choose(DrawWindow::Tool::Choose);
    window.drag({60, 30}, {60, 30});
    window.hold({60, 90}, true);
    window.release();
    window.choose(DrawWindow::Tool::Arrow);
    CHECK(window.hand().chosen().size() == 2);
    const std::uint32_t before = markAt(window, 0).style.color;
    pen.SelectedBrushIndex(third);
    CHECK(markAt(window, 0).style.color == markAt(window, 1).style.color && markAt(window, 0).style.color != before);
    CHECK(markAt(window, 0).style.width == 9 && markAt(window, 1).style.width == 3);
    pen.SelectedStrokeWidth(6);
    CHECK(markAt(window, 0).style.width == 6 && markAt(window, 1).style.width == 6);
}

// A line by hand gets longer and no thicker, also while it is held.
void stretchesALineByHand() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.draw(line(50));
    window.choose(DrawWindow::Tool::Choose);
    window.drag({100, 50}, {100, 50});
    window.hold({180, 50});
    window.moveHeld({340, 50});
    const auto shown = controls::findInside<xaml::Shapes::Polyline>(controls::part<xaml::Controls::Canvas>(contentOf(window), L"Marks"));
    CHECK(shown && shown.StrokeThickness() == 10 && shown.RenderTransform().try_as<xaml::Media::TranslateTransform>());
    CHECK(std::abs(shown.Points().GetAt(shown.Points().Size() - 1).X - shown.Points().GetAt(0).X - 320) < 0.1);
    window.release();
    CHECK(std::abs(marks::frameOf(markAt(window, 0)).right - 340) <= 1);
}

void changesWithTheKeys() {
    Tested tested(plain(400, 200, 0xFFFFFFFF));
    waitForTools(tested);
    DrawWindow& window = tested.window;
    window.choose(DrawWindow::Tool::Box);
    window.drag({50, 30}, {150, 90});
    window.drag({200, 30}, {300, 90});
    window.choose(DrawWindow::Tool::Choose);
    const auto press = [&](WORD key, std::initializer_list<int> held, auto holds) {
        test::pressKey(window.window().window(), key, held);
        return test::waitFor(holds, [&] {
            tested.handle();
            return true;
        }, 3000);
    };
    const auto left = [&](std::size_t i) { return marks::frameOf(markAt(window, i)).left; };
    CHECK(press(VK_ESCAPE, {}, [&] { return window.hand().chosen().empty(); }) && pieces(window).size() == 2);
    CHECK(press(VK_TAB, {}, [&] { return window.hand().chosen() == std::vector{markAt(window, 0).id}; }));
    CHECK(press(VK_TAB, {}, [&] { return window.hand().chosen() == std::vector{markAt(window, 1).id}; }));
    CHECK(press(VK_RIGHT, {}, [&] { return left(1) == 201; }));
    CHECK(press(VK_RIGHT, {VK_SHIFT}, [&] { return left(1) == 211; }));
    CHECK(press('Z', {VK_CONTROL}, [&] { return left(1) == 200; }));  // both at once
    CHECK(press('D', {VK_CONTROL}, [&] { return pieces(window).size() == 3; }));
    CHECK(press(VK_DELETE, {}, [&] { return pieces(window).size() == 2; }));
    CHECK(press(VK_TAB, {}, [&] { return window.hand().chosen().size() == 1; }));
    CHECK(press(VK_ESCAPE, {}, [&] { return window.hand().chosen().empty(); }) && pieces(window).size() == 2);

    // From a blur that is chosen on to a mark, and then only that one goes.
    window.choose(DrawWindow::Tool::Blur);
    window.drag({320, 100}, {390, 190});
    window.choose(DrawWindow::Tool::Choose);
    window.drag({350, 150}, {350, 150});
    CHECK(!window.chosenBlurPlace().empty());
    CHECK(press(VK_TAB, {}, [&] { return window.hand().chosen().size() == 1; }) && window.chosenBlurPlace().empty());
    CHECK(press(VK_DELETE, {}, [&] { return pieces(window).size() == 2; }) && blurredPlaces(pieces(window)).size() == 1);
    BYTE none[256]{};
    SetKeyboardState(none);
}

// Windows shows a new line until the picture has it, and must not show it any longer.
void takesTheInkOver() {
    Tested tested;
    DrawWindow& window = tested.window;
    const auto ink = controls::findInside<xaml::Controls::InkCanvas>(window.window().root()).InkPresenter().StrokeContainer();
    ink.AddStrokes(line(50));
    window.draw(ink.GetStrokes());
    CHECK(window.dryingStrokes() == 1 && window.onScreen().size() == 1);
    CHECK(test::waitFor([&] { return window.dryingStrokes() == 0; }, [&] {
        tested.handle();
        return true;
    }, 3000));
    CHECK(strokesOn(window) == 1 && pixel(window.result(), 100, 50) == 0xFFFF0000);
}

// Whatever a pen of Windows has drawn looks the same when it is made again from its mark.
void keepsItsStrokesAsTheyAre() {
    InkDrawingAttributes pencil = InkDrawingAttributes::CreateForPencil();
    pencil.Color(Red);
    pencil.Size({12, 12});
    InkDrawingAttributes highlighter;
    highlighter.Color(Yellow);
    highlighter.Size({6, 18});
    highlighter.PenTip(winrt::Windows::UI::Input::Inking::PenTipShape::Rectangle);
    highlighter.DrawAsHighlighter(true);
    InkDrawingAttributes pen;
    pen.Color(Red);
    pen.Size({5, 5});
    pen.FitToCurve(true);
    for (const InkDrawingAttributes& how : {pen, pencil, highlighter}) {
        InkStrokeBuilder builder;
        builder.SetDefaultDrawingAttributes(how);
        const auto points = winrt::single_threaded_vector<InkPoint>();
        for (int i = 0; i <= 12; ++i) {
            points.Append(InkPoint({20 + 12.0f * static_cast<float>(i), i % 2 == 0 ? 30.0f : 70.5f}, 0.2f + 0.05f * static_cast<float>(i)));
        }
        const marks::Mark mark = marks::markOf(builder.CreateStrokeFromInkPoints(points, winrt::Windows::Foundation::Numerics::float3x2::identity()));
        marks::Mark again = marks::markOf(marks::strokeOf(std::get<marks::Ink>(mark.what)));
        // Whoever paints it knows these two from the mark.
        again.style = mark.style;
        std::get<marks::Ink>(again.what).pen.kind = std::get<marks::Ink>(mark.what).pen.kind;
        const Rect whole{0, 0, 200, 100};
        const Image white = plain(200, 100, 0xFFFFFFFF);
        const Image once = SheetPainter(white).drawn({.pieces = {mark}, .crop = whole});
        const Image twice = SheetPainter(white).drawn({.pieces = {again}, .crop = whole});
        CHECK(std::ranges::equal(once.pixels(), twice.pixels()) && !std::ranges::equal(once.pixels(), white.pixels()));
    }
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
    window.draw(line(80, Red, false, 20, 380));
    CHECK(redIn(window.result(), {100, 75, 300, 85}) > 1700);  // what is drawn later lies on it
    // Nobody hears what nobody can read.
    const auto picture = controls::part<xaml::Controls::Image>(contentOf(window), L"Picture");
    CHECK(xaml::Automation::AutomationProperties::GetFullDescription(picture).empty());

    // It can be taken away by itself, and be chosen under the line too.
    window.drag({200, 60}, {200, 60});
    CHECK((window.chosenBlurPlace() == Rect{100, 20, 300, 100}));
    window.drag({10, 190}, {10, 190});
    window.drag({200, 80}, {200, 80});
    CHECK((window.chosenBlurPlace() == Rect{100, 20, 300, 100}));
    PostMessageW(window.window().window(), WM_NULL, 0, 0);
    window.drag({10, 190}, {10, 190});
    CHECK(window.chosenBlurPlace().empty());
    CHECK(pieces(window).size() == 5);
    window.rubOutAt({200, 40}, true);
    CHECK(pieces(window).size() == 4 && redIn(window.result(), {100, 45, 300, 55}) > 1500 && strokesOn(window) == 4);
    window.run(Command::Undo);
    window.rubOutAt({200, 100}, true);  // beside everything
    window.rubOutAt({200, 40}, false);  // over the line on it, and on over the blur itself, which isn't enough
    CHECK(pieces(window).size() == 4 && redIn(window.result(), {100, 20, 300, 100}) == 0);
    window.run(Command::Undo);
    window.rubOutAt({40, 50}, true);  // the line that goes on beside it
    CHECK(pieces(window).size() == 4 && redIn(window.result(), {20, 45, 100, 55}) == 0);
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
    CHECK(pieces(window).size() == 1);
    window.hold({60, 60});
    window.run(Command::Undo);
    window.moveHeld({100, 100});
    window.release();
    CHECK(pieces(window).empty());
    window.choose(DrawWindow::Tool::Blur);
    window.drag({100, 20}, {300, 100});
    window.hold({200, 60});
    window.run(Command::Undo);
    window.release();
    CHECK(window.chosenBlurPlace().empty() && pieces(window).empty());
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
    CHECK(pieces(window).size() == 1 && wordsAt(window, 0).text == L"Hidden");
    window.rubOutAt({141, 60}, true);
    CHECK(pieces(window).empty());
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
    window.drag({10, 10}, {10, 10});
    tested.handle();
    CHECK(window.hand().chosen().size() == 1);  // with a frame around it that is far longer than the window
    window.choose(DrawWindow::Tool::Arrow);
    CHECK(pieces(window).size() == 1 && redIn(window.result(), {50, 150, 400, 200}) > 50);
    window.run(Command::Undo);
    window.run(Command::Redo);
    window.run(Command::Undo);

    // Words can't be pushed out of reach.
    window.choose(DrawWindow::Tool::Text);
    window.drag({50, 60}, {50, 60});
    window.type(L"jump");
    window.drag({390, 190}, {390, 190});
    window.drag({60, 60}, {5000, 5000});
    const Rect left = marks::frameOf(markAt(window, 0)).intersected({0, 0, 400, 200});
    CHECK(left.width() >= 12 && left.height() >= 12);

    // What was emptied is a change too, and what was only opened is none.
    window.run(Command::Undo);
    window.run(Command::Save);
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\a.png", 6}}) && !window.isOn(Command::Save));
    window.drag({60, 60}, {60, 60});
    CHECK(!window.isOn(Command::Save));
    window.type(L"");
    CHECK(window.isOn(Command::Save));
    window.run(Command::Save);
    CHECK(pieces(window).empty());
}

// The picture in the window goes on from what it had, and has to come out as the file does.
void showsWhatItSaves() {
    const Rect whole{0, 0, 300, 160};
    const Image page = ui::samplePage(300, 160);
    SheetPainter painter(page);
    const marks::Mark words = painter.measured({.id = 1, .style = {.color = 0xE61B1B, .width = 48}, .what = marks::Words{.at = {40, 10}, .text = L"just\njoin", .room = 260}});
    const marks::Mark box{.id = 2, .style = {.color = 0x0063B1, .width = 5}, .what = marks::Shape{.kind = marks::Shape::Kind::Box, .from = {60, 20}, .to = {200, 90}}};
    marks::Mark marker = marks::markOf(*begin(line(80, Yellow, true)));
    marker.id = 3;
    const Blur blur{.area = {30, 0, 120, 70}, .chance = 5};
    const auto isSame = [&](const std::vector<Piece>& pieces) {
        return std::ranges::equal(painter.shown(pieces).pixels(), SheetPainter(page).drawn({.pieces = pieces, .crop = whole}).pixels());
    };
    CHECK(isSame({words}) && isSame({words, blur}) && isSame({words, blur, marker}) && isSame({words, blur, marker, box}));
    CHECK(isSame({words, marker, box}) && isSame({}) && isSame({box, words}));
    CHECK(redIn(painter.drawn({.pieces = {words}, .crop = whole}), {30, 0, 40, 160}) > 0);  // a j reaches to the left of its own place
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
    CHECK((window.drawing().now().crop == Rect{0, 0, 200, 100}) && strokesOn(window) == 1);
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
        CHECK(xaml::Controls::Primitives::FlyoutBase::GetAttachedFlyout(tools.Children().GetAt(1).template as<xaml::FrameworkElement>()) != nullptr);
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
        showsEveryToolInANarrowWindow();
        hearsThePointerAllAround();
        drawsArrowsAndBoxes();
        writesWords();
        deletesNoWordsWhileTheyAreWritten();
        closesWhileSomebodyWrites();
        changesWhatIsThere();
        changesOnlyWhatIsNew();
        stretchesALineByHand();
        changesWithTheKeys();
        takesTheInkOver();
        keepsItsStrokesAsTheyAre();
        blursForGood();
        survivesAnUndoInTheMiddle();
        oneTouchTakesOneThing();
        writesALotAndAtTheEdge();
        showsWhatItSaves();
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
