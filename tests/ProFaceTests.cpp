// The real window for drawing in Pro mode. It never reaches the screen, and no mouse is used: what a person does comes
// as keys to the window, the way Narrator does it, or straight to what is in the hand.

#include "Check.h"
#include "DrawSamples.h"
#include "Narrator.h"
#include "TestsApart.h"
#include "WindowContents.h"
#include "draw/ProFace.h"
#include "draw/ProMarkup.h"
#include "win/Registry.h"

#include "../probes/LargeText.h"

#include <cmath>
#include <cstdio>

using namespace snip;
using namespace snip::draw;
using namespace snip::test;
using winrt::Windows::System::VirtualKey;
using xaml::Controls::Primitives::ToggleButton;

namespace {

struct Pro : Drawer {
    explicit Pro(Image picture = plain(400, 200)) : Drawer(Mode::Pro, std::move(picture)) {
        CHECK(until([this] { return view().shown() != nullptr; }));
    }
    [[nodiscard]] ProFace& face() { return static_cast<ProFace&>(window.face()); }
    [[nodiscard]] SheetView& view() { return face().picture(); }
    bool press(VirtualKey pressed, bool ctrl = false, bool shift = false) { return face().press(pressed, ctrl, shift); }
    void use(Tool tool) { face().toolOptions().choose(tool); }
    // So wide that the second row has room for everything.
    void widen() {
        resize(window.window().window(), 1600, 700);
        CHECK(until([this] { return content().ActualWidth() > 1500 && content().ActualHeight() > 600; }));
        handle();
    }
    // With the button held at the end of it, unless it `counts`.
    void drag(float x, float y, float toX, float toY, bool counts = true) {
        window.change([&] { model().pressMarks({.x = x, .y = y}, 1, 6, false); });
        window.change([&] { model().hand().move({.x = toX, .y = toY}, false); });
        if (counts) {
            window.change([&] { model().hand().release(true); });
        }
    }
    void type(const wchar_t* box, Setting setting, const wchar_t* words) {
        part<xaml::Controls::TextBox>(box).Text(words);
        CHECK(face().boxes().press(setting, VirtualKey::Enter));
    }
    [[nodiscard]] bool shows(const wchar_t* name) { return part<xaml::UIElement>(name).Visibility() == xaml::Visibility::Visible; }
    [[nodiscard]] std::wstring wordsIn(const wchar_t* name) { return std::wstring(part<xaml::Controls::TextBlock>(name).Text()); }
    [[nodiscard]] bool isInView(const wchar_t* name) {
        const auto each = part<xaml::FrameworkElement>(name);
        const auto at = each.TransformToVisual(content()).TransformPoint({0, 0});
        return each.ActualWidth() > 0 && at.X >= 0 && at.X + each.ActualWidth() <= content().ActualWidth() && at.Y >= 0;
    }
};

void tellsNarratorWhatThereIs() {
    Pro pro;
    pro.widen();
    pro.use(Tool::Box);
    pro.drag(50, 40, 150, 100);
    pro.use(Tool::Select);
    const auto reads = [&](const std::function<bool(const Reader&)>& act) {
        return asNarrator(pro.window.window().window(), [&](const auto& holds) { pro.until(holds, 200'000); }, act);
    };
    CHECK(reads([](const Reader& reader) {
        for (const wchar_t* const name :
             {L"Undo", L"Redo", L"Choose", L"Move the picture", L"Zoom", L"Pick a color", L"Crop", L"Blur part of the picture", L"Dim the rest", L"Pen",
              L"Highlighter", L"Eraser", L"Ruler", L"Line", L"Arrow", L"Box", L"Circle", L"Add text", L"Numbers", L"Add a picture", L"Pin", L"Copy", L"Save as", L"Save",
              L"See more", L"Duplicate", L"Delete", L"Bring to front", L"Send to back", L"Zoom out", L"Zoom in", L"Zoom, 100%"}) {
            if (!reader.has(name, UIA_ButtonControlTypeId)) {
                std::fprintf(stderr, "no button %ls\n", name);
                CHECK(false);
            }
        }
        for (const wchar_t* const name : {L"Thickness", L"How round the corners are", L"Opacity", L"Distance from the left", L"Distance from the top", L"Width", L"Height"}) {
            if (!reader.has(name, UIA_EditControlTypeId)) {
                std::fprintf(stderr, "no box %ls\n", name);
                CHECK(false);
            }
        }
        CHECK(!reader.isOn(L"Redo") && reader.isOn(L"Undo") && reader.isOn(L"Save"));
        CHECK(reader.has(L"400 x 200, 1 mark, 1 chosen, Not saved yet", UIA_GroupControlTypeId) && reader.has(L"Zoom", UIA_SliderControlTypeId));
        return reader.toggle(L"Circle");
    }));
    CHECK(pro.until([&] { return pro.model().tool() == Tool::Ellipse; }));
}

void addsAnotherPicture() {
    Pro pro;
    const auto button = pro.part<xaml::Controls::Button>(L"AddPicture");
    const auto problem = [&] { return pro.part<xaml::UIElement>(L"Problem").Visibility() == xaml::Visibility::Visible; };
    pro.use(Tool::Arrow);
    pro.isNoPicture = true;
    press(button);
    CHECK(pro.until(problem) && pro.marks().empty() && pro.model().tool() == Tool::Arrow);
    pro.isNoPicture = false;
    pro.logo = plain(60, 40, 0xFFFF0000);
    press(button);
    CHECK(pro.until([&] { return pro.marks().size() == 1 && !problem(); }) && pro.model().tool() == Tool::Select);
    CHECK((marks::frameOf(pro.marks()[0]) == Rect{170, 80, 230, 120}) && redIn(pro.window.result(), {0, 0, 400, 200}) == 2400);
    CHECK(pro.shows(L"OpacityOptions") && pro.shows(L"SizeOptions") && !pro.shows(L"ColorOptions") && !pro.shows(L"ThicknessOptions"));
    pro.type(L"MarkWidth", Setting::MarkWidth, L"120");
    CHECK((marks::frameOf(pro.marks()[0]) == Rect{170, 80, 290, 160}) && redIn(pro.window.result(), {0, 0, 400, 200}) == 9600);
}

void drawsAndChanges() {
    Pro pro;
    pro.widen();
    pro.use(Tool::Box);
    CHECK(pro.wordsIn(L"ToolWords") == L"Box" && pro.shows(L"ColorOptions") && pro.shows(L"ThicknessOptions") && pro.shows(L"CornerOptions") && pro.shows(L"OpacityOptions"));
    CHECK(!pro.shows(L"TextSizeOptions") && !pro.shows(L"PictureOptions") && !pro.shows(L"MarkCommands"));
    pro.drag(50, 40, 150, 100, false);
    CHECK(pro.marks().empty() && redIn(*pro.view().shown(), {0, 0, 400, 200}) == 0);
    pro.window.change([&] { pro.model().hand().release(true); });
    CHECK(pro.marks().size() == 1 && redIn(*pro.view().shown(), {45, 45, 55, 95}) > 60 && redIn(*pro.view().shown(), {60, 50, 140, 90}) == 0);

    // It is still chosen, and its place, size and look are in the second row.
    pro.use(Tool::Select);
    CHECK(pro.shows(L"MarkCommands") && pro.shows(L"PlaceOptions") && pro.shows(L"SizeOptions") && !pro.shows(L"PictureOptions"));
    pro.type(L"MarkLeft", Setting::MarkLeft, L"80");
    pro.type(L"MarkWidth", Setting::MarkWidth, L"200");
    pro.type(L"Thickness", Setting::Thickness, L"10");
    CHECK((marks::frameOf(pro.marks()[0]) == Rect{80, 40, 280, 100}) && pro.marks()[0].style.width == 10);
    CHECK(redIn(pro.window.result(), {76, 45, 84, 95}) > 350);
    press(pro.part<xaml::UIElement>(L"Duplicate"));
    CHECK(pro.until([&] { return pro.marks().size() == 2; }) && pro.wordsIn(L"CountOfMarks") == L"2 marks" && pro.wordsIn(L"ChosenCount") == L"1 chosen");
    const marks::MarkId copy = pro.marks()[1].id;
    press(pro.part<xaml::UIElement>(L"ToBack"));
    CHECK(pro.until([&] { return pro.marks()[0].id == copy; }));
    press(pro.part<xaml::UIElement>(L"Delete"));
    CHECK(pro.until([&] { return pro.marks().size() == 1; }));

    // With nothing in hand it is about the snip itself.
    CHECK(pro.shows(L"PictureOptions") && pro.shows(L"BorderOptions") && pro.shows(L"RotateOptions") && !pro.shows(L"ColorOptions") && !pro.shows(L"MarkCommands"));
    CHECK(pro.wordsIn(L"ToolWords") == L"Picture" && pro.wordsIn(L"ToolHelp") == L"Click a mark to change it." && pro.part<xaml::Controls::TextBox>(L"Width").Text() == L"400");
}

// The line that Windows draws comes out where it was drawn, however large the picture shows.
void takesTheInkOver() {
    Pro pro;
    pro.use(Tool::Pen);
    CHECK(pro.view().paper().use() == InkPaper::Use::Drawing);
    pro.type(L"Thickness", Setting::Thickness, L"12");
    pro.widen();  // so that all of the picture shows
    for (const std::uint32_t percent : {100u, 200u}) {
        pro.view().zoomTo(percent);
        const auto paper = pro.part<xaml::FrameworkElement>(L"Ink");
        const auto picture = pro.part<xaml::FrameworkElement>(L"Shown");
        CHECK(pro.until([&] { return std::abs(picture.Width() - 4.0 * percent) < 1; }));
        // Of the snip. Both stand in the same canvas. Where they were drawn last is no help, since nobody sees this window.
        const auto toPaper = [&](double x, double y) {
            using xaml::Controls::Canvas;
            const double scale = picture.Width() / 400;
            return winrt::Windows::Foundation::Point{static_cast<float>(Canvas::GetLeft(picture) + x * scale - Canvas::GetLeft(paper)),
                                                     static_cast<float>(Canvas::GetTop(picture) + y * scale - Canvas::GetTop(paper))};
        };
        const auto from = toPaper(150, 100);
        const auto to = toPaper(250, 100);
        CHECK(std::abs(from.Y - to.Y) < 0.01f);
        pro.view().paper().take(line(from.Y, Red, false, from.X, to.X));
        CHECK(pro.marks().size() == 1 && pro.marks()[0].style.width == 12);
        const Image result = pro.window.result();
        CHECK(redIn(result, {155, 96, 245, 104}) == 90 * 8 && redIn(result, {0, 0, 400, 90}) == 0 && redIn(result, {0, 110, 400, 200}) == 0);
        CHECK(redIn(result, {0, 0, 140, 200}) == 0 && redIn(result, {260, 0, 400, 200}) == 0);
        pro.window.run(Command::Undo);
    }

    // Nor is there a tip as wide as this, so our own hand draws it. And with other tools nothing of Windows is in the way.
    pro.view().zoomTo(400);
    pro.type(L"Thickness", Setting::Thickness, L"40");
    CHECK(pro.view().paper().use() == InkPaper::Use::Nothing);
    pro.view().zoomTo(100);
    CHECK(pro.until([&] { return pro.view().paper().use() == InkPaper::Use::Drawing; }));
    pro.use(Tool::Arrow);
    CHECK(pro.view().paper().use() == InkPaper::Use::Nothing);
}

void laysTheRulerThere() {
    Pro pro;
    CHECK(!pro.view().ruler());
    pro.use(Tool::Select);
    pro.use(Tool::Ruler);  // it is for the pens, so it brings one
    CHECK(pro.model().tool() == Tool::Pen && pro.view().ruler() && pro.view().ruler().IsVisible());
    CHECK(pro.part<ToggleButton>(L"RulerTool").IsChecked().Value() && pro.part<ToggleButton>(L"PenTool").IsChecked().Value());
    pro.use(Tool::Highlighter);
    CHECK(pro.view().ruler().IsVisible());
    pro.use(Tool::Box);
    CHECK(!pro.view().ruler().IsVisible());
    pro.use(Tool::Pen);
    pro.use(Tool::Ruler);
    CHECK(!pro.view().ruler().IsVisible() && pro.model().tool() == Tool::Pen);
}

void hasTheKeys() {
    Pro pro;
    CHECK(pro.until([&] { return pro.view().hasFocus(); }));  // before anybody has clicked on anything
    CHECK(pro.afterKey('R', {}, [&] { return pro.model().tool() == Tool::Box; }));
    pro.drag(50, 40, 150, 100);
    pro.drag(200, 40, 300, 100);
    CHECK(pro.afterKey(VK_ESCAPE, {}, [&] { return pro.model().tool() == Tool::Select || pro.model().hand().chosen().empty(); }));
    CHECK(pro.press(VirtualKey::V) && pro.model().tool() == Tool::Select);
    pro.window.change([&] { pro.model().hand().choose({}); });
    const auto isChosen = [&](std::size_t mark) { return pro.model().hand().chosen() == std::vector{pro.marks()[mark].id}; };
    const auto left = [&](std::size_t mark) { return marks::frameOf(pro.marks()[mark]).left; };
    CHECK(pro.press(VirtualKey::Tab) && isChosen(0) && pro.press(VirtualKey::Tab) && isChosen(1));
    CHECK(pro.press(VirtualKey::Right) && left(1) == 201 && pro.press(VirtualKey::Right, false, true) && left(1) == 211);
    CHECK(pro.press(VirtualKey::Z, true) && left(1) == 200);  // both at once
    CHECK(pro.press(VirtualKey::D, true) && pro.marks().size() == 3 && pro.press(VirtualKey::Delete) && pro.marks().size() == 2);
    CHECK(pro.press(VirtualKey::A, true) && pro.model().hand().chosen().size() == 2);
    CHECK(pro.press(VirtualKey::C, true) && pro.sent.size() == 1 && pro.written.size() == 1);  // the whole snip, whatever is chosen
    CHECK(pro.written[0].width() == 400 && redIn(pro.written[0], {45, 45, 55, 95}) > 60);
    CHECK(pro.press(VirtualKey::Escape) && pro.model().hand().chosen().empty() && !pro.press(VirtualKey::Escape));

    // After a click where there is nothing to click on
    clickOnNothing(pro.window.window().root());
    CHECK(pro.afterKey('P', {}, [&] { return pro.model().tool() == Tool::Pen; }));
    CHECK(pro.press(VirtualKey::Escape) && pro.model().tool() == Tool::Select);

    // From part to part, and round again
    pro.view().focus();
    std::vector<std::wstring> parts;
    for (int i = 0; i < 4; ++i) {
        CHECK(pro.press(VirtualKey::F6));
        pro.handle();
        parts.push_back(pro.focused());
    }
    CHECK(parts.size() == 4 && parts[0] != parts[1] && parts[1] != parts[2] && parts[2] != parts[3] && pro.view().hasFocus());
}

void writesWords() {
    Pro pro;
    const auto save = pro.part<xaml::Controls::Button>(L"Save");
    pro.use(Tool::Words);
    CHECK(!save.IsEnabled() && pro.wordsIn(L"SavedState") == L"Saved" && pro.shows(L"TextSizeOptions"));
    pro.drag(60, 60, 60, 60);
    CHECK(pro.view().layer().isWriting() && pro.marks().empty());
    pro.view().layer().type(L"Look here");
    CHECK(pro.until([&] { return save.IsEnabled(); }) && pro.wordsIn(L"SavedState") == L"Not saved yet");
    CHECK(SendMessageW(pro.window.window().window(), WM_QUERYENDSESSION, 0, 0) == FALSE);  // Windows waits for these too
    pro.window.run(Command::Save);
    CHECK(pro.written.size() == 1 && redIn(pro.written[0], {60, 40, 300, 120}) > 100 && pro.marks().size() == 1);
    CHECK(std::get<marks::Words>(pro.marks()[0].what).text == L"Look here");
}

// Windows says a moment later that something was written, and the window can be gone by then.
void closesWhileSomebodyWrites() {
    Pro other;
    {
        Pro pro;
        pro.use(Tool::Words);
        pro.drag(60, 60, 60, 60);
        pro.view().layer().type(L"Not saved");
    }
    other.handle();
    other.handle();
    CHECK(other.window.window().step(0));
}

void cropsTurnsAndFrames() {
    Pro pro;
    const auto finished = [&] { return finishedSize(pro.model().sheet()); };
    pro.use(Tool::Crop);
    CHECK(pro.shows(L"CropPlaceOptions") && pro.shows(L"CropSizeOptions") && pro.shows(L"CropOptions") && !pro.window.isOn(Command::ApplyCrop));
    CHECK(pro.press(VirtualKey::Left, false, true) && pro.press(VirtualKey::Right) && pro.window.isOn(Command::ApplyCrop));  // its corner, and all of it
    CHECK((pro.model().cropFrame() == Area{.left = 1, .top = 0, .right = 400, .bottom = 200}));
    CHECK(pro.press(VirtualKey::Escape) && !pro.model().hasCropToApply());
    pro.use(Tool::Crop);
    pro.type(L"CropWidth", Setting::CropWidth, L"300");
    CHECK(pro.press(VirtualKey::Enter) && (finished() == Extent{300, 200}) && pro.model().tool() != Tool::Crop);

    pro.use(Tool::Select);
    press(pro.part<xaml::UIElement>(L"Rotate"));
    CHECK(pro.until([&] { return finished() == Extent{200, 300}; }) && pro.view().shown()->width() * 3 == pro.view().shown()->height() * 2);
    pro.type(L"BorderWidth", Setting::BorderWidth, L"8");
    CHECK((finished() == Extent{216, 316}) && pro.shows(L"BorderColorOptions") && pro.shows(L"SnipBorder") && pro.wordsIn(L"SizeOfSnip") == L"216 x 316");
    pro.type(L"Scale", Setting::Scale, L"50");
    CHECK((finished() == Extent{116, 166}));
    const Image result = pro.window.result();
    CHECK(result.width() == 116 && result.height() == 166);
    while (pro.window.isOn(Command::Undo)) {
        pro.window.run(Command::Undo);
    }
    CHECK((finished() == Extent{400, 200}) && !pro.shows(L"SnipBorder") && !pro.window.isOn(Command::Save));
}

void zooms() {
    Pro pro;
    const auto slider = pro.part<xaml::Controls::Slider>(L"ZoomSlider");
    const auto reads = [&] { return std::wstring(winrt::unbox_value_or<winrt::hstring>(pro.part<xaml::Controls::Button>(L"ZoomPercent").Content(), L"")); };
    CHECK(pro.view().percent() == 100 && reads() == L"100%" && slider.Value() == 4);
    press(pro.part<xaml::UIElement>(L"ZoomLarger"));
    CHECK(pro.until([&] { return pro.view().percent() == 200; }) && reads() == L"200%" && slider.Value() == 5);
    CHECK(pro.until([&] { return pro.part<xaml::FrameworkElement>(L"Shown").Width() > 401; }));  // and so does the snip
    slider.Value(3);
    CHECK(pro.until([&] { return pro.view().percent() == 75; }) && reads() == L"75%");
    CHECK(pro.press(static_cast<VirtualKey>(VK_OEM_MINUS), true) && pro.view().percent() == 50);
}

void opensItsMenus() {
    Pro pro;
    press(pro.part<xaml::UIElement>(L"More"));
    CHECK(pro.until([&] { return pro.face().menu() != nullptr; }));
    CHECK(itemOf(pro.face().menu(), L"Settings") && itemOf(pro.face().menu(), L"Easy mode"));
    pro.face().menu().Hide();

    pro.use(Tool::Arrow);
    pro.drag(50, 40, 150, 100);
    pro.use(Tool::Select);
    const auto openAt = [&] {  // with the key for menus
        const auto before = pro.face().menu();
        pro.view().focus();
        pressKey(pro.window.window().window(), VK_APPS);
        CHECK(pro.until([&] { return pro.face().menu() != before; }));
        return pro.face().menu();
    };
    const auto menu = openAt();
    CHECK(itemOf(menu, L"Duplicate").KeyboardAcceleratorTextOverride() == L"Ctrl+D" && itemOf(menu, L"Bring to front") && itemOf(menu, L"Send to back"));
    CHECK(itemOf(menu, L"Use this look for new arrows") && itemOf(menu, L"Choose all"));
    press(itemOf(menu, L"Delete"));
    CHECK(pro.until([&] { return pro.marks().empty(); }));
    menu.Hide();
    // On the snip itself it is the menu that a snip has everywhere, without what can't be done now.
    const auto words = [](const xaml::Controls::MenuFlyout& which) {
        std::wstring all;
        for (const auto& each : which.Items()) {
            const auto item = each.try_as<xaml::Controls::MenuFlyoutItem>();
            all += item ? std::wstring(item.Text()) + L"." : L"|";
        }
        return all;
    };
    const std::wstring there = words(openAt());
    std::printf("the menu has %ls\n", there.c_str());
    CHECK(there == L"Copy.Pin.|Save.Save as.|Share.Print.Open with.|Rotate.|Settings.");
}

// The tools always stay, and what the second row has no room for goes behind a button.
void foldsItsOptions() {
    Pro pro;
    pro.use(Tool::Box);
    pro.drag(50, 40, 150, 100);
    pro.use(Tool::Select);
    const HWND window = pro.window.window().window();
    const auto more = pro.part<ToggleButton>(L"MoreOptions");
    const auto row = pro.part<xaml::FrameworkElement>(L"OptionsRow");
    const auto becomes = [&](int width) {
        resize(window, width, 600);
        CHECK(pro.until([&] { return std::abs(pro.content().ActualWidth() - width) < 40; }));
        pro.handle();
    };
    becomes(1600);
    CHECK(!pro.shows(L"MoreOptions") && pro.isInView(L"MarkHeight") && pro.shows(L"SaveWords"));
    const double usual = row.ActualHeight();
    becomes(800);
    CHECK(pro.shows(L"MoreOptions") && !more.IsChecked().Value() && !pro.shows(L"SizeOptions") && row.ActualHeight() == usual);
    for (const editing::ToolPart& tool : toolParts()) {
        CHECK(pro.isInView(tool.name));
    }
    for (const wchar_t* const name : {L"Undo", L"Pin", L"Copy", L"SaveAs", L"Save", L"More", L"Duplicate", L"Delete", L"ToFront", L"ToBack", L"MoreOptions"}) {
        const auto one = pro.part<xaml::FrameworkElement>(name);
        const auto at = one.TransformToVisual(pro.content()).TransformPoint({0, 0});
        std::printf("%ls at %.1f, %.1f with %.1f x %.1f, shown %d, in view %d, of %.1f\n", name, at.X, at.Y, one.ActualWidth(), one.ActualHeight(), pro.shows(name), pro.isInView(name),
                    pro.content().ActualWidth());
        CHECK(pro.isInView(name));
    }

    // Behind it they stand over the picture, which stays where it is.
    const auto place = pro.part<xaml::FrameworkElement>(L"PicturePlace");
    const auto top = [&] { return place.TransformToVisual(pro.content()).TransformPoint({0, 0}).Y; };
    const float before = top();
    const auto isOpen = [&] { return more.IsChecked().Value() && pro.isInView(L"MarkHeight"); };
    toggle(more);
    CHECK(pro.until(isOpen) && top() == before);
    CHECK(pro.press(VirtualKey::Escape) && !more.IsChecked().Value() && !pro.shows(L"SizeOptions") && pro.model().hand().chosen().size() == 1);
    toggle(more);
    CHECK(pro.until(isOpen));
    pro.use(Tool::Pen);
    CHECK(!more.IsChecked().Value());
    pro.use(Tool::Eraser);  // which has none, so there is nothing to open
    CHECK(!pro.shows(L"MoreOptions"));
}

// Whatever the tool, the picture stays where it is.
void keepsThePictureStill() {
    Pro pro;
    const auto place = pro.part<xaml::FrameworkElement>(L"PicturePlace");
    const auto top = [&] { return place.TransformToVisual(pro.content()).TransformPoint({0, 0}).Y; };
    for (const int width : {1300, 800}) {
        resize(pro.window.window().window(), width, 600);
        CHECK(pro.until([&] { return std::abs(pro.content().ActualWidth() - width) < 40; }));
        pro.use(Tool::Select);
        pro.handle();
        const float usual = top();
        for (const editing::ToolPart& tool : toolParts()) {
            pro.use(tool.tool);
            pro.handle();
            if (top() != usual) {
                std::fprintf(stderr, "with %ls at %d the picture moves from %.1f to %.1f\n", tool.name, width, usual, top());
                CHECK(false);
            }
        }
    }
}

// Windows' own text size goes up to 225 percent.
template <int Percent>
void showsAllWords() {
    const probe::LargeText text(Percent);
    Pro pro;
    pro.use(Tool::Box);
    pro.drag(50, 40, 150, 100);
    for (const int width : {1280, 960, 800}) {
        resize(pro.window.window().window(), width, 700);
        for (const Tool tool : {Tool::Select, Tool::Zoom, Tool::Crop, Tool::Pen, Tool::Words, Tool::Box, Tool::Blur}) {
            pro.use(tool);
            WindowsLook look = pro.window.window().look();
            look.textPercent = Percent;
            std::vector<std::wstring> cut;
            // What has only just come in still has to grow, as it would have by itself.
            const bool isRight = pro.until([&] {
                text.enlarge(pro.content());
                pro.face().fitLook(look);
                (void)pro.window.window().step(20);
                cut = cutOffIn(pro.content());
                return cut.empty() && pro.content().ActualWidth() < width;
            }, 5000);
            for (const std::wstring& each : cut) {
                std::fprintf(stderr, "at %d %% and %d pixels with tool %d this isn't whole: %ls\n", Percent, width, static_cast<int>(tool), each.c_str());
            }
            CHECK(isRight);
        }
    }
}

void hasReadableWordsInEveryTheme() {
    Pro pro;
    pro.use(Tool::Select);
    for (const auto theme : {xaml::ElementTheme::Dark, xaml::ElementTheme::Light, xaml::ElementTheme::Dark}) {
        pro.window.window().setTheme(theme);
        for (const wchar_t* const name : {L"SelectTool", L"ArrowTool", L"SaveAs", L"Rotate"}) {
            const auto words = controls::findInside<xaml::Controls::ContentPresenter>(pro.part<xaml::Controls::Control>(name));
            CHECK(pro.until([&] {
                const auto color = words.Foreground().as<xaml::Media::SolidColorBrush>().Color();
                return theme == xaml::ElementTheme::Dark ? color.G > 0xC0 : color.G < 0x40;
            }, 5000));
        }
    }
}

void saysWhatWentWrong() {
    Pro pro;
    pro.isFull = true;
    pro.use(Tool::Box);
    pro.drag(50, 40, 150, 100);
    pro.window.run(Command::Save);
    CHECK(pro.shows(L"Problem") && !pro.wordsIn(L"ProblemWords").empty() && pro.window.isOn(Command::Save));
    press(pro.part<xaml::UIElement>(L"CloseProblem"));
    CHECK(pro.until([&] { return !pro.shows(L"Problem"); }));
}

// As they were used last, in the next window too.
void keepsItsTools() {
    const OwnKey key(L"Tools");
    const auto open = [&](const std::function<void(DrawWindow&, ProFace&)>& meanwhile) {
        DrawWindow window({.picture = plain(200, 100),
                           .snip = 1,
                           .saved = {L"D:\\Work\\a.png", 5},
                           .mode = Mode::Pro,
                           .registry = key.name(),
                           .isUnseen = true,
                           .write = {},
                           .remove = {},
                           .isAppThere = [] { return true; },
                           .send = [](const link::Message&) { return true; },
                           .startApp = {}});
        meanwhile(window, static_cast<ProFace&>(window.face()));
        PostMessageW(window.window().window(), WM_CLOSE, 0, 0);
        window.run();
    };
    open([](DrawWindow& window, ProFace& face) {
        CHECK(window.model().tool() == Tool::Pen);
        face.toolOptions().choose(Tool::Arrow);
        window.change([&] { window.model().set(Setting::Color, 0x0063B1); });
        window.change([&] { window.model().set(Setting::Thickness, 9); });
        face.toolOptions().choose(Tool::Eraser);
    });
    open([](DrawWindow& window, ProFace&) {
        CHECK(window.model().tool() == Tool::Arrow && window.model().value(Setting::Color) == 0x0063B1 && window.model().value(Setting::Thickness) == 9);
    });
}

const TestsByName Tests{
    {"tellsNarratorWhatThereIs", tellsNarratorWhatThereIs},
    {"addsAnotherPicture", addsAnotherPicture},
    {"drawsAndChanges", drawsAndChanges},
    {"takesTheInkOver", takesTheInkOver},
    {"laysTheRulerThere", laysTheRulerThere},
    {"hasTheKeys", hasTheKeys},
    {"writesWords", writesWords},
    {"closesWhileSomebodyWrites", closesWhileSomebodyWrites},
    {"cropsTurnsAndFrames", cropsTurnsAndFrames},
    {"zooms", zooms},
    {"opensItsMenus", opensItsMenus},
    {"foldsItsOptions", foldsItsOptions},
    {"keepsThePictureStill", keepsThePictureStill},
    {"showsAllWords100", showsAllWords<100>},
    {"showsAllWords150", showsAllWords<150>},
    {"showsAllWords225", showsAllWords<225>},
    {"hasReadableWordsInEveryTheme", hasReadableWordsInEveryTheme},
    {"saysWhatWentWrong", saysWhatWentWrong},
    {"keepsItsTools", keepsItsTools},
};

}  // namespace

int main(int count, char** arguments) { return runApart(Tests, count, arguments); }
