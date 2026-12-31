// The real window for drawing, with Windows' own ink, in Easy mode, and the way from there to Pro mode and back. What
// a person would draw with a pen is put there as strokes. Its registry place is its own and is removed again.

#include "Check.h"
#include "DrawSamples.h"
#include "TestsApart.h"
#include "WindowContents.h"
#include "draw/EasyFace.h"
#include "win/Registry.h"

#include <memory>

using namespace snip;
using namespace snip::draw;
using namespace snip::test;
using controls::findInside;
using What = link::Message::What;
using xaml::Controls::InkToolbar;
using xaml::Controls::InkToolbarTool;

namespace {

struct Easy : Drawer {
    explicit Easy(Image picture = plain(200, 100)) : Drawer(Mode::Easy, std::move(picture)) {
        // Until its tools have come, which takes Windows a moment.
        CHECK(until([this] { return tools().GetToolButton(InkToolbarTool::BallpointPen) != nullptr; }));
        handle();
    }
    [[nodiscard]] EasyFace& face() { return static_cast<EasyFace&>(window.face()); }
    [[nodiscard]] InkToolbar tools() { return findInside<InkToolbar>(content()); }
    void draw(const Strokes& strokes) { face().paper().take(strokes); }
};

void takesTheKeysAtOnce() {
    Easy easy;
    CHECK(easy.until([&] { return easy.focused() == L"Room"; }));
}

void hearsItsKeysAfterAClickOnNothing() {
    Easy easy;
    easy.draw(line(50));
    clickOnNothing(easy.window.window().root());
    CHECK(easy.afterKey('Z', {VK_CONTROL}, [&] { return easy.marks().empty(); }));
    CHECK(easy.afterKey('Y', {VK_CONTROL}, [&] { return easy.marks().size() == 1; }));
    clickOnNothing(easy.window.window().root());
    CHECK(easy.afterKey('Z', {VK_CONTROL}, [&] { return easy.marks().empty(); }));
}

void drawsAndErases() {
    Easy easy;
    DrawWindow& window = easy.window;
    CHECK(!window.isOn(Command::Undo) && !window.isOn(Command::Save) && window.isOn(Command::Copy));
    for (const float y : {20.0f, 50.0f, 80.0f}) {
        easy.draw(line(y));
    }
    CHECK(easy.marks().size() == 3 && window.isOn(Command::Undo) && window.isOn(Command::Save) && easy.face().onScreen() == easy.marks());
    easy.face().rubOutAt({100, 50}, true);
    CHECK(easy.marks().size() == 2 && pixel(window.result(), 100, 50) == White);
    window.run(Command::Undo);
    CHECK(easy.marks().size() == 3 && pixel(window.result(), 100, 50) == 0xFFFF0000);
    for (int i = 0; i < 3; ++i) {
        window.run(Command::Undo);
    }
    CHECK(easy.marks().empty() && !window.isOn(Command::Undo) && !window.isOn(Command::Save));
}

// Windows shows a new line until the picture has it, and must not show it any longer.
void takesTheInkOver() {
    Easy easy;
    const auto ink = findInside<xaml::Controls::InkCanvas>(easy.content()).InkPresenter().StrokeContainer();
    ink.AddStrokes(line(50));
    easy.draw(ink.GetStrokes());
    CHECK(easy.face().paper().drying() == 1 && easy.face().onScreen().size() == 1);
    CHECK(easy.until([&] { return easy.face().paper().drying() == 0; }));
    CHECK(easy.marks().size() == 1 && pixel(easy.window.result(), 100, 50) == 0xFFFF0000);
}

// With larger text in Windows the words beside the icons would be cut off otherwise.
void hasRoomForLargerWords() {
    Easy easy;
    const auto bar = easy.part<xaml::Controls::CommandBar>(L"Results");
    for (const auto& [textPercent, height] : {std::pair(100, 40.0), std::pair(225, 60.0), std::pair(100, 40.0)}) {
        controls::fitToWords(bar, textPercent);
        CHECK(easy.until([&] { return bar.ActualHeight() == height; }));
    }
}

// Windows cuts off what has no room between the two groups of buttons.
void showsEveryToolInANarrowWindow() {
    Easy easy;
    const HWND window = easy.window.window().window();
    const auto content = easy.content();
    const auto tools = easy.tools();
    const auto results = easy.part<xaml::Controls::CommandBar>(L"Results");
    const auto leftOf = [&](const xaml::FrameworkElement& part) { return part.TransformToVisual(content).TransformPoint({0, 0}).X; };
    for (const int width : {1000, 800}) {
        resize(window, width, 600);
        CHECK(easy.until([&] {
            return content.ActualWidth() < width && content.ActualWidth() > width - 40 && leftOf(tools) >= 3 * 48 &&
                   leftOf(tools) + tools.ActualWidth() <= leftOf(results) + 1 && leftOf(results) + results.ActualWidth() <= content.ActualWidth() + 1;
        }));
    }
    // Longer words than there is room for go, and the icons stay.
    const auto first = results.PrimaryCommands().GetAt(0).as<xaml::Controls::AppBarButton>();
    const winrt::hstring usual = first.Label();
    const winrt::hstring longer = L"As in a language that needs far more letters for the same thing";
    using xaml::Controls::CommandBarDefaultLabelPosition;
    const auto stand = [&](CommandBarDefaultLabelPosition where) { return easy.until([&] { return results.DefaultLabelPosition() == where; }); };
    first.Label(longer);
    resize(window, 820, 600);
    CHECK(stand(CommandBarDefaultLabelPosition::Collapsed));

    // While a snip is cropped the row is hidden, and nobody knows how wide it is.
    first.Label(usual);
    press(easy.part<xaml::Controls::AppBarButton>(L"Crop"));
    easy.window.run(Command::CancelCrop);
    CHECK(stand(CommandBarDefaultLabelPosition::Right));
    press(easy.part<xaml::Controls::AppBarButton>(L"Crop"));
    first.Label(longer);
    easy.handle();
    easy.window.run(Command::CancelCrop);
    CHECK(stand(CommandBarDefaultLabelPosition::Collapsed));
}

void crops() {
    Easy easy;
    DrawWindow& window = easy.window;
    const auto cropped = [&] { return recorder::asRect(easy.model().sheet().framing.crop); };
    const auto isCropping = [&] { return easy.model().tool() == Tool::Crop; };
    // Narrator calls it the area to crop, but only as long as it is.
    const auto name = [&] { return xaml::Automation::AutomationProperties::GetName(easy.part<xaml::Controls::ScrollViewer>(L"Room")); };
    easy.draw(line(50));
    const auto crop = easy.part<xaml::Controls::AppBarButton>(L"Crop");
    press(crop);
    CHECK(easy.until(isCropping) && !name().empty());
    easy.face().dragCrop(CropGrip::TopLeft, 50, 30);
    window.run(Command::CancelCrop);
    CHECK(!isCropping() && name().empty() && (cropped() == Rect{0, 0, 200, 100}));
    press(crop);
    CHECK(easy.until(isCropping));
    easy.face().dragCrop(CropGrip::TopLeft, 50, 30);
    press(easy.part<xaml::Controls::AppBarButton>(L"Done"));
    CHECK(easy.until([&] { return cropped() == Rect{50, 30, 200, 100}; }));
    const Image result = window.result();
    CHECK(result.width() == 150 && result.height() == 70 && pixel(result, 50, 20) == 0xFFFF0000);
    press(crop);  // it can also get larger again
    CHECK(easy.until(isCropping));
    easy.face().dragCrop(CropGrip::TopLeft, -500, -500);
    window.run(Command::ApplyCrop);
    CHECK((cropped() == Rect{0, 0, 200, 100}));
    press(crop);  // Done says so too when nothing was moved
    CHECK(easy.until(isCropping));
    press(easy.part<xaml::Controls::AppBarButton>(L"Done"));
    CHECK(easy.until([&] { return !isCropping(); }) && easy.marks().size() == 1);
}

void savesAndCloses() {
    Easy easy;
    DrawWindow& window = easy.window;
    CHECK(easy.title() == L"a.png");
    easy.draw(line(50));
    window.run(Command::Save);
    CHECK(easy.sent.size() == 1 && easy.sent[0].isSnip && easy.sent[0].recording == 7);
    CHECK(easy.written.size() == 1 && pixel(easy.written[0], 100, 50) == 0xFFFF0000);
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\b.png", 6}}));
    CHECK(easy.title() == L"b.png" && !window.isOn(Command::Save));
    window.run(Command::SaveAs);
    CHECK(easy.sent.size() == 1 && window.isOn(Command::SaveAs));  // nothing was chosen
    easy.chosen = L"D:\\Work\\c.png";
    window.run(Command::SaveAs);
    CHECK(easy.sent.size() == 2 && easy.sent[1].target == L"D:\\Work\\c.png");
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\c.png", 7}}));
    CHECK(easy.title() == L"c.png");
    easy.sent.pop_back();
    easy.written.pop_back();

    easy.draw(line(80));
    PostMessageW(window.window().window(), WM_CLOSE, 0, 0);
    easy.handle();
    CHECK(easy.sent.size() == 1 && window.window().step(0));  // it asks first
    easy.hasNoMemory = true;
    window.run(Command::Save);
    CHECK(window.life().problem() && !window.life().problem()->why && window.life().hasUnsaved());
    easy.hasNoMemory = false;
    // Windows waits for as long as the drawing would be lost.
    CHECK(SendMessageW(window.window().window(), WM_QUERYENDSESSION, 0, 0) == FALSE);
    easy.handle();
    window.answer(DrawLife::Answer::Cancel);
    easy.isFull = true;
    window.answer(DrawLife::Answer::Save);
    CHECK(window.life().problem()->why == SaveFailure::DiskFull && easy.sent.size() == 1);
    CHECK(easy.part<xaml::UIElement>(L"Problem").Visibility() == xaml::Visibility::Visible);
    easy.isFull = false;
    window.run(Command::Save);
    CHECK(!window.life().problem() && easy.sent.size() == 2);
    CHECK(easy.part<xaml::UIElement>(L"Problem").Visibility() == xaml::Visibility::Collapsed);
}

// Everything that is there stays when the person changes the mode, and can be undone in the other one.
void changesTheMode() {
    Easy easy;
    DrawWindow& window = easy.window;
    easy.draw(line(50));
    const Image drawn = window.result();
    const auto isSame = [&] { return std::ranges::equal(window.result().pixels(), drawn.pixels()); };
    press(easy.part<xaml::Controls::AppBarButton>(L"More"));
    CHECK(easy.until([&] { return easy.face().menu() != nullptr; }));
    press(itemOf(easy.face().menu(), L"Settings"));
    CHECK(easy.until([&] { return easy.settingsOpened == 1; }));
    press(itemOf(easy.face().menu(), L"Pro mode"));
    CHECK(easy.until([&] { return window.mode() == Mode::Pro && easy.content().IsLoaded(); }));
    CHECK(easy.kept == std::vector{Mode::Pro} && easy.marks().size() == 1 && isSame() && window.isOn(Command::Undo) && window.isOn(Command::Save));
    window.run(Command::Undo);
    CHECK(easy.marks().empty());
    window.run(Command::Redo);

    // What is only begun counts by then.
    window.change([&] { easy.model().choose(Tool::Crop); });
    window.change([&] { easy.model().dragCrop(easy.model().cropFrame(), CropGrip::Left, 20, 0); });
    window.run(Command::EasyMode);
    CHECK(easy.until([&] { return window.mode() == Mode::Easy && easy.content().IsLoaded(); }));
    CHECK(easy.kept.size() == 2 && easy.model().sheet().framing.crop.left == 20 && easy.model().tool() == Tool::Select);
    CHECK(easy.until([&] { return easy.focused() == L"Room"; }));
    easy.draw(line(80));
    CHECK(easy.marks().size() == 2 && easy.face().onScreen() == easy.marks());
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK(easy.marks().size() == 1 && isSame());
}

void remembersThePen() {
    const OwnKey key(L"Pen");
    const std::wstring& place = key.name();
    const auto make = [&] {
        return std::make_unique<DrawWindow>(DrawWindow::Setup{.picture = plain(100, 100),
                                                              .snip = 1,
                                                              .saved = {},
                                                              .registry = place,
                                                              .isUnseen = true,
                                                              .write = {},
                                                              .remove = {},
                                                              .isAppThere = [] { return true; },
                                                              .send = [](const link::Message&) { return true; },
                                                              .startApp = {}});
    };
    const auto openAndClose = [&](bool atOnce, const std::function<void(const InkToolbar& tools)>& meanwhile = {}) {
        const auto window = make();
        for (int i = 0; !atOnce && i < 30; ++i) {
            window->window().show();
            window->window().step(10);
        }
        if (meanwhile) {
            meanwhile(findInside<InkToolbar>(window->window().root()));
        }
        PostMessageW(window->window().window(), WM_CLOSE, 0, 0);
        window->run();  // nothing has changed, so it just ends
    };
    openAndClose(false);
    CHECK(readUserNumber(place.c_str(), L"Tool").has_value());
    CHECK(!readUserNumber(place.c_str(), L"PenInk") && !readUserNumber(place.c_str(), L"PenWidth"));  // nobody has chosen one
    // Earlier versions stored the place in the list of colors. And Pro mode has wider pens than there are here.
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"HighlighterColor", 3);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"HighlighterWidth", 180);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"PenWidth", 9);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"PenColor", 100000);  // there is no such color
    openAndClose(true);  // perhaps before the pens are there, and then nothing may be written
    CHECK(readUserNumber(place.c_str(), L"HighlighterColor") == 3u);
    openAndClose(false);
    const auto pen = [](const InkToolbar& tools, InkToolbarTool tool) { return tools.GetToolButton(tool).as<xaml::Controls::InkToolbarPenButton>(); };
    openAndClose(false, [&](const auto& tools) {
        // The menus are there from the start. In high contrast only what is chosen in them counts.
        CHECK(xaml::Controls::Primitives::FlyoutBase::GetAttachedFlyout(pen(tools, InkToolbarTool::BallpointPen)) != nullptr);
        CHECK(pen(tools, InkToolbarTool::Highlighter).SelectedBrushIndex() == 3 && pen(tools, InkToolbarTool::BallpointPen).SelectedStrokeWidth() == 9);
        pen(tools, InkToolbarTool::BallpointPen).SelectedBrushIndex(5);
    });
    // The color itself, wherever it stands in the list the next time
    const auto chosen = readUserNumber(place.c_str(), L"PenInk");
    CHECK(chosen.has_value() && !readUserNumber(place.c_str(), L"HighlighterInk") && readUserNumber(place.c_str(), L"HighlighterWidth") == 180u);
    openAndClose(false, [&](const auto& tools) { CHECK(pen(tools, InkToolbarTool::BallpointPen).SelectedBrushIndex() == 5); });
    CHECK(readUserNumber(place.c_str(), L"PenInk") == chosen);
}

const TestsByName Tests{
    {"takesTheKeysAtOnce", takesTheKeysAtOnce},
    {"hearsItsKeysAfterAClickOnNothing", hearsItsKeysAfterAClickOnNothing},
    {"drawsAndErases", drawsAndErases},
    {"takesTheInkOver", takesTheInkOver},
    {"hasRoomForLargerWords", hasRoomForLargerWords},
    {"showsEveryToolInANarrowWindow", showsEveryToolInANarrowWindow},
    {"crops", crops},
    {"savesAndCloses", savesAndCloses},
    {"changesTheMode", changesTheMode},
    {"remembersThePen", remembersThePen},
};

}  // namespace

int main(int count, char** arguments) { return runApart(Tests, count, arguments); }
