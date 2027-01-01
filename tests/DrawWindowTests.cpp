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
    // A line in the picture. What the paper has counts from its own corner, which is that of the room.
    [[nodiscard]] Strokes lineAt(float y) {
        const Point corner = face().paperCorner();
        const auto x = static_cast<float>(corner.x);
        return line(y - static_cast<float>(corner.y), Red, false, 20 - x, 180 - x);
    }
    void draw(float y) { face().paper().take(lineAt(y)); }
    [[nodiscard]] double left(const xaml::UIElement& part) { return part.TransformToVisual(content()).TransformPoint({0, 0}).X; }
    [[nodiscard]] double top(const xaml::UIElement& part) { return part.TransformToVisual(content()).TransformPoint({0, 0}).Y; }
};

bool isAt(double place, double wanted) { return std::abs(place - wanted) <= 1; }

void takesTheKeysAtOnce() {
    Easy easy;
    CHECK(easy.until([&] { return easy.focused() == L"Room"; }));
}

void hearsItsKeysAfterAClickOnNothing() {
    Easy easy;
    easy.draw(50);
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
        easy.draw(y);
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
    ink.AddStrokes(easy.lineAt(50));
    easy.face().paper().take(ink.GetStrokes());
    CHECK(easy.face().paper().drying() == 1 && easy.face().onScreen().size() == 1);
    CHECK(easy.until([&] { return easy.face().paper().drying() == 0; }));
    CHECK(easy.marks().size() == 1 && pixel(easy.window.result(), 100, 50) == 0xFFFF0000);
}

// Every place is that in Windows' own window of that size, which is 14 wider than what one sees of it.
void hasEverythingWhereWindowsHasIt() {
    Easy easy;
    const HWND window = easy.window.window().window();
    const auto content = easy.content();
    const auto fresh = easy.part<xaml::UIElement>(L"New");
    const auto touch = easy.part<xaml::UIElement>(L"TouchWriting");
    const auto crop = easy.part<xaml::UIElement>(L"Crop");
    const auto zoom = easy.face().button(L"Zoom");
    const auto ground = easy.part<xaml::UIElement>(L"Ground");
    const auto undo = easy.face().button(L"Undo");
    resize(window, 1214, 807);
    CHECK(easy.until([&] { return isAt(content.ActualWidth(), 1198) && isAt(easy.left(zoom), 990); }));
    CHECK(isAt(easy.left(fresh), 0) && isAt(easy.top(fresh), 32) && isAt(easy.left(undo), 106));
    CHECK(isAt(easy.left(touch), 448) && isAt(easy.left(easy.tools()), 488) && isAt(easy.left(crop), 688) && isAt(easy.top(ground), 72));

    // One row is enough for as long as all three groups have room.
    resize(window, 694, 607);
    CHECK(easy.until([&] { return isAt(content.ActualWidth(), 678) && isAt(easy.left(zoom), 470); }) && isAt(easy.top(fresh), 32));
    resize(window, 674, 607);
    CHECK(easy.until([&] { return easy.top(fresh) > 200; }));
    resize(window, 100, 100);  // no smaller than Windows' own, and all of it is there
    CHECK(easy.until([&] { return isAt(content.ActualWidth(), 500) && isAt(content.ActualHeight(), 320) && isAt(easy.left(zoom), 292); }));
    CHECK(isAt(easy.top(fresh), 280) && isAt(easy.top(zoom), 280) && isAt(easy.left(touch), 110) && isAt(easy.top(touch), 32) && isAt(easy.top(ground), 72));

    // While a snip is cropped nobody knows how wide the rest is.
    press(crop);
    CHECK(easy.until([&] { return easy.model().tool() == Tool::Crop; }));
    CHECK(fresh.Visibility() == xaml::Visibility::Visible && easy.part<xaml::UIElement>(L"LeftGroup").Visibility() == xaml::Visibility::Collapsed);
    resize(window, 1214, 807);
    CHECK(easy.until([&] { return isAt(content.ActualWidth(), 1198); }));
    easy.window.run(Command::CancelCrop);
    CHECK(easy.until([&] { return isAt(easy.top(fresh), 32) && isAt(easy.left(zoom), 990); }));
}

void zooms() {
    Easy little;
    CHECK(little.until([&] { return isAt(little.face().percent(), 100); }));
    CHECK(little.afterKey(VK_OEM_PLUS, {VK_CONTROL}, [&] { return isAt(little.face().percent(), 200); }));
    CHECK(little.afterKey(VK_OEM_PLUS, {VK_CONTROL}, [&] { return isAt(little.face().percent(), 300); }));
    little.window.face().zoomTo({.percent = 800, .middle = {.x = 100, .y = 50}});
    CHECK(little.until([&] { return isAt(little.face().percent(), 400); }) && little.window.face().zoom().percent == 400);
    CHECK(little.afterKey('0', {VK_CONTROL}, [&] { return isAt(little.face().percent(), 100); }));

    // As much as has room, with 24 free on each side.
    Easy large(plain(4000, 1000));
    const auto room = large.part<xaml::FrameworkElement>(L"Room");
    const double best = (room.ActualWidth() - 48) / 40;
    CHECK(large.until([&] { return std::abs(large.face().percent() - best) < 0.1; }));
    CHECK(large.window.face().zoom() == editing::Zoom{});
    CHECK(large.afterKey('1', {VK_CONTROL}, [&] { return isAt(large.face().percent(), 100); }));
    const editing::Zoom now = large.window.face().zoom();
    CHECK(now.percent == 100 && isAt(now.middle.x, 2000) && isAt(now.middle.y, 500));
    CHECK(large.afterKey(VK_OEM_MINUS, {VK_CONTROL}, [&] { return isAt(large.face().percent(), 75); }));
    resize(large.window.window().window(), 1100, 700);
    large.handle();
    CHECK(isAt(large.face().percent(), 75));  // only what fits in changes with the window
}

// A line belongs where it was drawn, however large the snip shows and wherever its paper begins.
void drawsWhereThePenWas() {
    Easy easy(plain(3000, 2000));
    const auto isRight = [&] {
        const Rect place = marks::frameOf(easy.marks().back());  // of the middle of the line
        return std::abs(place.top - 50) <= 1 && std::abs(place.left - 20) <= 1 && std::abs(place.right - 180) <= 1;
    };
    CHECK(easy.until([&] { return easy.face().percent() < 60; }) && easy.face().paperCorner().y < 0);
    easy.draw(50);
    CHECK(isRight());
    CHECK(easy.afterKey('1', {VK_CONTROL}, [&] { return isAt(easy.face().percent(), 100); }));
    easy.draw(50);
    CHECK(isRight());
}

void crops() {
    Easy easy;
    DrawWindow& window = easy.window;
    const auto cropped = [&] { return recorder::asRect(easy.model().sheet().framing.crop); };
    const auto isCropping = [&] { return easy.model().tool() == Tool::Crop; };
    // Narrator calls it the area to crop, but only as long as it is.
    const auto name = [&] { return xaml::Automation::AutomationProperties::GetName(easy.part<xaml::Controls::ScrollViewer>(L"Room")); };
    easy.draw(50);
    const auto crop = easy.part<xaml::Controls::Button>(L"Crop");
    press(crop);
    CHECK(easy.until(isCropping) && !name().empty());
    easy.face().dragCrop(CropGrip::TopLeft, 50, 30);
    window.run(Command::CancelCrop);
    CHECK(!isCropping() && name().empty() && (cropped() == Rect{0, 0, 200, 100}));
    press(crop);
    CHECK(easy.until(isCropping));
    easy.face().dragCrop(CropGrip::TopLeft, 50, 30);
    press(easy.face().button(L"Apply"));
    CHECK(easy.until([&] { return cropped() == Rect{50, 30, 200, 100}; }));
    const Image result = window.result();
    CHECK(result.width() == 150 && result.height() == 70 && pixel(result, 50, 20) == 0xFFFF0000);
    press(crop);  // it can also get larger again
    CHECK(easy.until(isCropping));
    easy.face().dragCrop(CropGrip::TopLeft, -500, -500);
    window.run(Command::ApplyCrop);
    CHECK((cropped() == Rect{0, 0, 200, 100}));
    press(crop);  // Apply says so too when nothing was moved
    CHECK(easy.until(isCropping));
    press(easy.face().button(L"Apply"));
    CHECK(easy.until([&] { return !isCropping(); }) && easy.marks().size() == 1);

    // With the keys, one corner after the other.
    press(crop);
    CHECK(easy.until(isCropping));
    const auto corner = findInside<xaml::Controls::ContentControl>(easy.part<xaml::Controls::Canvas>(L"CropFrame"));
    CHECK(corner.Focus(xaml::FocusState::Keyboard));
    CHECK(easy.afterKey(VK_RIGHT, {}, [&] { return easy.model().cropFrame().left == 5; }));
    CHECK(easy.afterKey(VK_DOWN, {}, [&] { return easy.model().cropFrame().top == 5; }));
    CHECK(easy.afterKey(VK_RETURN, {}, [&] { return cropped() == Rect{5, 5, 200, 100}; }));
}

void savesAndCloses() {
    Easy easy;
    DrawWindow& window = easy.window;
    CHECK(easy.title() == L"The Next Snipping Tool");  // and never the name of a file
    easy.draw(50);
    window.run(Command::Save);
    CHECK(easy.sent.size() == 1 && easy.sent[0].isSnip && easy.sent[0].recording == 7);
    CHECK(easy.written.size() == 1 && pixel(easy.written[0], 100, 50) == 0xFFFF0000);
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\b.png", 6}}));
    CHECK(easy.title() == L"The Next Snipping Tool" && !window.isOn(Command::Save));
    window.run(Command::SaveAs);
    CHECK(easy.sent.size() == 1 && window.isOn(Command::SaveAs));  // nothing was chosen
    easy.chosen = L"D:\\Work\\c.png";
    window.run(Command::SaveAs);
    CHECK(easy.sent.size() == 2 && easy.sent[1].target == L"D:\\Work\\c.png");
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\c.png", 7}}));
    easy.sent.pop_back();
    easy.written.pop_back();

    easy.draw(80);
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
    easy.draw(50);
    const Image drawn = window.result();
    const auto isSame = [&] { return std::ranges::equal(window.result().pixels(), drawn.pixels()); };
    window.face().zoomTo({.percent = 230, .middle = {.x = 100, .y = 50}});
    CHECK(easy.until([&] { return isAt(easy.face().percent(), 230); }));
    press(easy.face().button(L"ProMode"));
    CHECK(easy.until([&] { return window.mode() == Mode::Pro && easy.content().IsLoaded(); }));
    CHECK(window.face().zoom().percent == 200 && easy.title() == L"a.png");
    RECT place{};
    GetWindowRect(window.window().window(), &place);
    CHECK(place.right - place.left >= 800 && place.bottom - place.top >= 420);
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
    easy.draw(80);
    CHECK(easy.marks().size() == 2 && easy.face().onScreen() == easy.marks());
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK(easy.marks().size() == 1 && isSame());
}

void hasACommandForEveryButton() {
    Easy easy;
    easy.draw(50);
    press(easy.face().button(L"OpenFile"));
    CHECK(easy.until([&] { return easy.filesAsked == 1; }));
    for (const wchar_t* const name : {L"OpenWith", L"Print", L"Share"}) {
        press(easy.face().button(name));
    }
    CHECK(easy.until([&] { return easy.given.size() == 3; }));
    CHECK(std::ranges::all_of(easy.given, [](const Image& each) { return pixel(each, 100, 50) == 0xFFFF0000; }));  // with what was drawn
    press(easy.face().button(L"Settings"));
    CHECK(easy.until([&] { return easy.settingsOpened == 1; }));
}

// The window is away meanwhile, and nothing of it is lost if there is no new snip.
void takesAnotherSnip() {
    Easy easy;
    easy.draw(50);
    const HWND window = easy.window.window().window();
    const auto isAway = [&] { return !IsWindowVisible(window); };
    const auto hasAsked = [&] { return !easy.sent.empty() && easy.sent.back().what == What::TakeSnip; };
    const auto hear = [&](What what) { return easy.window.hear({.what = what, .recording = 7, .isSnip = true}); };
    CHECK(easy.afterKey('N', {VK_CONTROL}, [&] { return !easy.window.isOn(Command::Redo); }) && !isAway());  // it asks first
    easy.window.answer(DrawLife::Answer::Cancel);
    easy.handle();
    CHECK(!isAway() && easy.sent.empty());
    easy.window.takeNew(0);
    easy.window.answer(DrawLife::Answer::DontSave);
    CHECK(easy.until([&] { return isAway() && hasAsked(); }) && easy.sent.back().recording == 7 && easy.sent.back().isSnip);
    CHECK(readUserNumber(easy.key.name().c_str(), L"Tool").has_value());  // the next window begins with the same pen
    CHECK(readUserNumber((easy.key.name() + L"\\Next").c_str(), L"Width").has_value());  // and right where this one is
    CHECK(hear(What::NoSnipTaken) && !isAway() && easy.marks().size() == 1 && easy.window.isOn(Command::Undo));
    CHECK(!readUserNumber((easy.key.name() + L"\\Next").c_str(), L"Width"));

    // After a moment, and then this one isn't needed any more.
    easy.window.run(Command::Undo);
    easy.sent.clear();
    press(easy.part<xaml::Controls::SplitButton>(L"New").Flyout().as<xaml::Controls::MenuFlyout>().Items().GetAt(1));
    CHECK(easy.until(isAway) && easy.sent.empty());
    CHECK(easy.until(hasAsked));
    CHECK(hear(What::SnipTaken) && !easy.window.bringForward());
    easy.window.run();  // and ends at once
}

void opensAFile() {
    Easy easy;
    easy.draw(50);
    const HWND window = easy.window.window().window();
    const auto hear = [&](What what) { return easy.window.hear({.what = what, .recording = 7, .isSnip = true}); };
    const auto problem = [&] { return easy.part<xaml::UIElement>(L"Problem").Visibility() == xaml::Visibility::Visible; };
    CHECK(easy.afterKey('O', {VK_CONTROL}, [&] { return easy.filesAsked == 1; }));  // and nothing was chosen
    easy.handle();
    CHECK(easy.window.isOn(Command::Undo) && easy.sent.empty());

    // Only now is there something to ask about.
    easy.file = NewSnip::Wanted{.what = What::OpenPicture, .file = {.place = L"D:\\Work\\b.jpg", .stamp = 9}};
    easy.window.run(Command::OpenFile);
    CHECK(easy.until([&] { return easy.filesAsked == 2; }));
    easy.handle();
    CHECK(easy.sent.empty());
    easy.window.answer(DrawLife::Answer::DontSave);
    CHECK(easy.until([&] { return easy.sent.size() == 1; }) && easy.sent[0].what == What::OpenPicture && easy.sent[0].recording == 7);
    CHECK(easy.sent[0].isSnip && easy.sent[0].saved.place == L"D:\\Work\\b.jpg" && easy.sent[0].saved.stamp == 9 && IsWindowVisible(window));
    CHECK(hear(What::NoSnipTaken) && problem() && easy.marks().size() == 1);
    easy.window.run(Command::Undo);
    CHECK(easy.until([&] { return !problem(); }));

    // Whatever is drawn while it is being opened isn't lost: then both windows stay.
    const auto open = [&](std::size_t asked) {
        easy.window.run(Command::OpenFile);
        return easy.until([&] { return easy.sent.size() == asked; });
    };
    CHECK(open(2));
    easy.draw(70);
    CHECK(hear(What::SnipTaken) && easy.window.bringForward() && easy.marks().size() == 1);
    easy.window.run(Command::Undo);

    CHECK(open(3) && hear(What::SnipTaken) && !easy.window.bringForward());
    easy.window.run();  // and ends at once
}

// The same as on the card and on the pin.
void hasTheMenuOfASnip() {
    Easy easy;
    const auto isOpen = [&] { return easy.face().menu() && easy.face().menu().IsOpen(); };
    CHECK(easy.afterKey(VK_APPS, {}, isOpen));
    std::wstring words;
    for (const auto& each : easy.face().menu().Items()) {
        const auto item = each.try_as<xaml::Controls::MenuFlyoutItem>();
        words += item ? std::wstring(item.Text()) + L"." : L"|";
    }
    CHECK(words == L"Copy.Pin.|Save as.|Share.Print.Open with.|Settings.");  // there is nothing to save yet
    press(itemOf(easy.face().menu(), L"Pin"));
    CHECK(easy.until([&] { return easy.sent.size() == 1; }) && easy.sent[0].what == What::PinSnip);
    easy.face().menu().Hide();

    press(easy.part<xaml::Controls::Button>(L"Crop"));
    CHECK(easy.until([&] { return easy.model().tool() == Tool::Crop && !isOpen(); }));
    CHECK(!easy.afterKey(VK_APPS, {}, isOpen));
}

// As in Windows' own window, the clipboard has the snip as it is after a crop.
void copiesWhatIsLeftAfterACrop() {
    Easy easy;
    easy.isOnClipboard = true;
    press(easy.part<xaml::Controls::Button>(L"Crop"));
    CHECK(easy.until([&] { return easy.model().tool() == Tool::Crop; }));
    easy.face().dragCrop(CropGrip::TopLeft, 20, 10);
    press(easy.face().button(L"Apply"));
    CHECK(easy.until([&] { return easy.sent.size() == 1; }) && easy.sent[0].what == What::RenewCopy);
    CHECK(easy.written.size() == 1 && easy.written[0].width() == 180 && easy.written[0].height() == 90);
    const auto icon = easy.face().button(L"Copy").Icon().as<xaml::Controls::FontIcon>();
    const winrt::hstring usual = icon.Glyph();
    CHECK(easy.window.hear({.what = What::GifCopied, .recording = 7, .isSnip = true}));
    easy.handle();
    CHECK(icon.Glyph() == usual);  // nobody has asked for it
}

// The same after each line, Undo and Redo. In Pro mode the person copies, and what somebody else has put there stays.
void copiesAfterEachChange() {
    Easy easy;
    const auto copiesSoFar = [&](std::size_t count) { return easy.until([&] { return easy.sent.size() == count; }); };
    const auto addBox = [&] { easy.window.change([&] { easy.model().addLines({{.id = 0, .what = marks::Shape{.from = {20, 20}, .to = {80, 60}}}}); }); };
    addBox();
    for (int i = 0; i < 20; ++i) {
        easy.handle();
    }
    CHECK(easy.sent.empty() && easy.written.empty());
    easy.isOnClipboard = true;
    addBox();
    CHECK(copiesSoFar(1) && easy.sent[0].what == What::RenewCopy);
    press(easy.face().button(L"Undo"));
    CHECK(copiesSoFar(2));
    press(easy.face().button(L"Redo"));
    CHECK(copiesSoFar(3) && easy.written.size() == 3);
    const auto isAlike = [&](std::size_t one, std::size_t other) { return std::ranges::equal(easy.written[one].pixels(), easy.written[other].pixels()); };
    CHECK(isAlike(0, 2) && !isAlike(0, 1));

    // The last one still gets there when the window closes at once.
    addBox();
    PostMessageW(easy.window.window().window(), WM_CLOSE, 0, 0);
    CHECK(easy.until([&] { return easy.sent.size() == 4; }));

    Drawer pro(Mode::Pro);
    pro.isOnClipboard = true;
    pro.window.change([&] { pro.model().addLines({{.id = 0, .what = marks::Shape{.from = {20, 20}, .to = {80, 60}}}}); });
    for (int i = 0; i < 20; ++i) {
        pro.handle();
    }
    CHECK(pro.sent.empty() && pro.written.empty());
}

// The ruler across the middle, with its upper edge there, and the protractor around it.
void placesItsRulers() {
    Easy easy;
    const auto control = easy.tools().GetMenuButton(xaml::Controls::InkToolbarMenuKind::Stencil).as<xaml::Controls::InkToolbarStencilButton>();
    const auto isInTheMiddle = [&](const auto& which, double right, double down) {
        const auto place = which.Transform();
        const Point corner = easy.face().paperCorner();
        return which.IsVisible() && isAt(place.m31 + right + static_cast<double>(corner.x), 100) && isAt(place.m32 + down + static_cast<double>(corner.y), 50);
    };
    control.IsChecked(true);
    // Windows makes them a moment after the button.
    CHECK(easy.until([&] {
        const auto ruler = control.Ruler();
        return ruler && isInTheMiddle(ruler, ruler.Length() / 2, 0);
    }));
    control.SelectedStencil(xaml::Controls::InkToolbarStencilKind::Protractor);
    CHECK(easy.until([&] {
        const auto protractor = control.Protractor();
        return protractor && isInTheMiddle(protractor, protractor.Radius(), protractor.Radius());
    }));
    CHECK(control.Ruler() && !control.Ruler().IsVisible());
}

// The icon turns into a check mark, and back.
void saysThatItIsCopied() {
    Easy easy;
    const auto icon = easy.face().button(L"Copy").Icon().as<xaml::Controls::FontIcon>();
    const winrt::hstring usual = icon.Glyph();
    easy.window.run(Command::Copy);
    CHECK(easy.window.hear({.what = What::GifCopied, .recording = 7, .isSnip = true}));
    CHECK(easy.until([&] { return icon.Glyph() == L"\uE73E"; }));
    CHECK(easy.until([&] { return icon.Glyph() == usual; }));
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
    const auto pen = [](const InkToolbar& tools, InkToolbarTool tool) { return tools.GetToolButton(tool).as<xaml::Controls::InkToolbarPenButton>(); };
    openAndClose(false, [&](const auto& tools) {
        const auto draws = [&](InkToolbarTool tool, const winrt::Windows::UI::Color& color, double width) {
            const auto each = pen(tools, tool);
            return each.SelectedBrush().template as<xaml::Media::SolidColorBrush>().Color() == color && each.SelectedStrokeWidth() == width;
        };
        CHECK(draws(InkToolbarTool::BallpointPen, {255, 0xE6, 0x1B, 0x1B}, 4) && draws(InkToolbarTool::Pencil, {255, 0, 0, 0}, 5));
        CHECK(draws(InkToolbarTool::Highlighter, {255, 0xFF, 0xE6, 0}, 12));
    });
    CHECK(readUserNumber(place.c_str(), L"Tool").has_value() && readUserNumber(place.c_str(), L"Finger").has_value());
    CHECK(!readUserNumber(place.c_str(), L"PenInk") && !readUserNumber(place.c_str(), L"PenWidth"));  // nobody has chosen one
    // Earlier versions stored the place in the list of colors. And Pro mode has wider pens than there are here.
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"HighlighterColor", 3);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"HighlighterWidth", 180);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"PenWidth", 9);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"PenColor", 100000);  // there is no such color
    openAndClose(true);  // perhaps before the pens are there, and then nothing may be written
    CHECK(readUserNumber(place.c_str(), L"HighlighterColor") == 3u);
    openAndClose(false);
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

// Where the last one was. The next one steps aside only for one that is still there.
void opensWhereTheLastOneWas() {
    const OwnKey key(L"Place");
    const auto open = [&](const std::function<void(DrawWindow& window)>& meanwhile) {
        DrawWindow window({.picture = plain(100, 100), .snip = 1, .saved = {}, .registry = key.name(), .isUnseen = true, .write = {}, .remove = {},
                           .isAppThere = [] { return true; }, .send = [](const link::Message&) { return true; }, .startApp = {}});
        window.window().show();
        window.window().step(10);
        meanwhile(window);
        PostMessageW(window.window().window(), WM_CLOSE, 0, 0);
        window.run();
    };
    open([](DrawWindow&) {});
    CHECK(!readUserNumber(key.name().c_str(), L"Left"));  // nobody has moved it
    open([](DrawWindow& window) {
        SendMessageW(window.window().window(), WM_ENTERSIZEMOVE, 0, 0);
        resize(window.window().window(), 700, 500);
        SendMessageW(window.window().window(), WM_EXITSIZEMOVE, 0, 0);
    });
    CHECK(readUserNumber(key.name().c_str(), L"Width") == 700u && readUserNumber(key.name().c_str(), L"Height") == 500u);
    const auto hasSize = [](int width, int height) {
        return [=](DrawWindow& window) {
            RECT place{};
            GetWindowRect(window.window().window(), &place);
            const auto dpi = static_cast<int>(GetDpiForWindow(window.window().window()));
            CHECK(isAt(MulDiv(place.right - place.left, 96, dpi), width) && isAt(MulDiv(place.bottom - place.top, 96, dpi), height));
        };
    };
    open(hasSize(700, 500));
    // One that stands where the one before made room for it, and only that one
    const std::wstring next = key.name() + L"\\Next";
    for (const wchar_t* name : {L"Left", L"Top", L"Maximized"}) {
        keepUserNumber(next.c_str(), name, 0);
    }
    keepUserNumber(next.c_str(), L"Width", 900);
    keepUserNumber(next.c_str(), L"Height", 600);
    open(hasSize(900, 600));
    open(hasSize(700, 500));
}

const TestsByName Tests{
    {"takesTheKeysAtOnce", takesTheKeysAtOnce},
    {"hearsItsKeysAfterAClickOnNothing", hearsItsKeysAfterAClickOnNothing},
    {"drawsAndErases", drawsAndErases},
    {"takesTheInkOver", takesTheInkOver},
    {"hasEverythingWhereWindowsHasIt", hasEverythingWhereWindowsHasIt},
    {"zooms", zooms},
    {"drawsWhereThePenWas", drawsWhereThePenWas},
    {"crops", crops},
    {"savesAndCloses", savesAndCloses},
    {"changesTheMode", changesTheMode},
    {"hasACommandForEveryButton", hasACommandForEveryButton},
    {"takesAnotherSnip", takesAnotherSnip},
    {"opensAFile", opensAFile},
    {"hasTheMenuOfASnip", hasTheMenuOfASnip},
    {"copiesWhatIsLeftAfterACrop", copiesWhatIsLeftAfterACrop},
    {"copiesAfterEachChange", copiesAfterEachChange},
    {"placesItsRulers", placesItsRulers},
    {"saysThatItIsCopied", saysThatItIsCopied},
    {"remembersThePen", remembersThePen},
    {"opensWhereTheLastOneWas", opensWhereTheLastOneWas},
};

}  // namespace

int main(int count, char** arguments) { return runApart(Tests, count, arguments); }
