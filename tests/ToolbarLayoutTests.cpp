#include "Check.h"
#include "core/Settings.h"
#include "theme/Look.h"
#include "ui/PanelLayout.h"
#include "ui/ToolbarLayout.h"

#include <algorithm>
#include <string>

using namespace snip;
using namespace snip::ui;
using Button = ToolbarButton;

namespace {

Size measure(std::wstring_view words, int fontSize, int width) {
    return {std::min(width, static_cast<int>(words.size()) * fontSize / 2), fontSize * 4 / 3};
}

Settings with(Look look) {
    Settings settings;
    applyLook(settings, look);
    return settings;
}

void showsExactlyWindowsOwnFive() {
    const std::vector five{Button::Rectangle, Button::Freeform, Button::Window, Button::FullScreen, Button::Close};
    CHECK(toolbarButtons(with(Look::LikeWindows), false) == five);

    // As wide as Windows' own, which is 243 with its clear edge of 1 pixel on each side.
    const auto layout = layOutToolbar(five, {}, windowsStyle(), 96, 100, measure);
    CHECK(layout.size.width == 241 && layout.size.height == 48);
    CHECK(layout.separators.size() == 1 && layout.separators[0] == (Rect{192, 14, 193, 34}));
    // In high contrast that edge is the line around it.
    const auto contrast = layOutToolbar(five, {}, windowsStyle(true), 96, 100, measure);
    CHECK((contrast.size == Size{243, 50}) && contrast.fromTop == 0 && contrast.buttons[0].place == layout.buttons[0].place.moved(1, 1));
    CHECK(contrast.separators[0] == layout.separators[0].moved(1, 1));
}

void alwaysShowsWhereSnipsGo() {
    const auto buttons = toolbarButtons(with(Look::LikeWindows), true);
    CHECK(buttons.size() == 6 && std::ranges::count(buttons, Button::Folder) == 1);
    const auto layout = layOutToolbar(buttons, {.folder = L"Client work"}, windowsStyle(), 96, 100, measure);
    const auto folder = std::ranges::find(layout.buttons, Button::Folder, &ToolbarLayout::ButtonPlace::button);
    CHECK(folder->words == L"Client work" && !folder->underline.empty());

    const auto off = layOutToolbar(toolbarButtons({}, false), {}, pickedStyle(), 96, 100, measure);
    const auto clipboard = std::ranges::find(off.buttons, Button::Folder, &ToolbarLayout::ButtonPlace::button);
    CHECK(clipboard->words.empty() && clipboard->underline.empty() && clipboard->glyph != folder->glyph);
    CHECK(nameOf(*clipboard) == L"Clipboard only" && nameOf(*folder) == L"Where snips go: Client work");
    // Only its icon and its arrow
    CHECK(!clipboard->arrow.empty() && clipboard->arrow.left > clipboard->icon.right && clipboard->place.width() < 70);
}

void offersEverythingInTheHeightOfWindows() {
    const std::vector all{Button::Rectangle, Button::Freeform, Button::Window, Button::FullScreen, Button::Gif,
                          Button::Folder,    Button::Panel,    Button::Delay,  Button::Settings,   Button::Close};
    CHECK(toolbarButtons({}, false) == all);
    const auto layout = layOutToolbar(all, {}, pickedStyle(), 96, 100, measure);
    CHECK(layout.size.height == 48 && layout.separators.size() == 3);
    const auto& settings = layout.buttons[8];
    CHECK(nameOf(settings) == L"Settings" && settings.place.width() == 48 && settings.icon.width() == 16);
    CHECK(layout.size.width < 510);
}

void leavesNoGaps() {
    for (const unsigned dpi : {96u, 120u, 144u, 192u, 288u}) {
        for (const int percent : {100, 225}) {
            for (const ToolbarStyle& style : {pickedStyle(), windowsStyle()}) {
                const auto layout = layOutToolbar(toolbarButtons({}, true), {.folder = std::wstring(200, L'x')}, style,
                                                  dpi, percent, measure);
                int x = 0;
                std::size_t separator = 0;
                for (const auto& button : layout.buttons) {
                    if (separator < layout.separators.size() && layout.separators[separator].left == x) {
                        x = layout.separators[separator++].right;
                    }
                    CHECK(button.place.left == x);
                    CHECK(button.icon.intersected(button.place) == button.icon);
                    CHECK(button.arrow.empty() || button.arrow.intersected(button.place) == button.arrow);
                    x = button.place.right;
                }
                CHECK(separator == layout.separators.size() && x == layout.size.width);
            }
        }
    }
}

void thePanelStaysStill() {
    PanelFacts facts;
    facts.position = {5, 7};
    const auto before = layOutPanel({}, facts, 96, 100, measure);
    facts.position = {-1204, 1079};
    facts.area = Size{1920, 1080};
    const auto after = layOutPanel({}, facts, 96, 100, measure);
    CHECK(after.rows.size() == 4 && after.cells.size() == 81 && !after.middle.line[0].empty());
    CHECK(after.rows[0].valueWords == L"-1204, 1079");
    CHECK(after.rows[1].valueWords == L"#000000" && !after.rows[1].swatch.empty());
    CHECK(after.rows[2].valueWords == L"Clipboard only");
    // The size comes with the area, below everything else, so nothing moves.
    CHECK(before.rows.size() == 3 && after.rows[3].valueWords == L"1920 x 1080");
    CHECK(before.comes > 0 && after.comes == 0 && before.size.width == after.size.width);
    CHECK(before.size.height + before.comes == after.size.height && before.cells == after.cells);
    for (std::size_t i = 0; i < before.rows.size(); ++i) {
        CHECK(before.rows[i].label == after.rows[i].label && before.rows[i].value == after.rows[i].value);
    }
}

void eachPartOfThePanelCanGo() {
    Settings settings;
    settings.panelMagnifier = settings.panelColor = false;
    const auto some = layOutPanel(settings, {}, 96, 100, measure);
    CHECK(some.cells.empty() && some.middle == look::DoubleOutline{} && some.rows.size() == 2);
    settings.panelPosition = settings.panelFolder = false;
    PanelFacts drawing;
    drawing.area = Size{20, 10};
    CHECK(layOutPanel(settings, {}, 96, 100, measure).size.width == 0);  // nothing to say until then
    CHECK(layOutPanel(settings, drawing, 96, 100, measure).rows.size() == 1);
    settings.panelSize = false;
    CHECK(layOutPanel(settings, drawing, 96, 100, measure).size.width == 0);
    settings.panelMagnifier = true;
    const auto only = layOutPanel(settings, {}, 96, 100, measure);
    CHECK(only.size.width == only.size.height && only.rows.empty());
}

void saysOnlyWhereItIs() {
    Settings minimal;
    minimal.panelMinimal = true;
    PanelFacts facts;
    facts.position = {5, 7};
    const auto before = layOutPanel(minimal, facts, 96, 100, measure);
    CHECK(before.isMinimal && before.cells.empty() && before.rows.size() == 2 && before.comes == 0);
    CHECK(before.rows[0].labelWords == L"X" && before.rows[0].valueWords == L"5" && before.rows[1].labelWords == L"Y" && before.rows[1].valueWords == L"7");
    facts.position = {1919, 1079};
    facts.area = Size{400, 300};  // which it doesn't say
    const auto after = layOutPanel(minimal, facts, 96, 100, measure);
    CHECK(after.size.width == before.size.width && after.size.height == before.size.height && after.rows[1].value == before.rows[1].value);
    CHECK(after.size.width < 60 && after.size.height < 40);
    facts.position = {-1204, 20};
    CHECK(layOutPanel(minimal, facts, 96, 100, measure).size.width > after.size.width);
    CHECK(layOutPanel(minimal, facts, 96, 225, measure).size.height > 2 * after.size.height);
}

void givesTheFolderItsWholeName() {
    // Words that are too long for a line go on in the next one, as Windows measures them.
    const auto breaking = [](std::wstring_view words, int size, int width) {
        const int whole = static_cast<int>(words.size()) * size / 2;
        return Size{std::min(whole, width * 2 / 3), whole > width ? 2 * size : size};
    };
    const std::vector<ToolbarButton> buttons{ToolbarButton::Folder, ToolbarButton::Close};
    const std::wstring name = L"Holiday pictures and documents 2026";
    const auto normal = layOutToolbar(buttons, {.folder = name}, pickedStyle(), 96, 100, breaking);
    CHECK(normal.buttons[0].wordsPlace.width() == 180);
    const auto large = layOutToolbar(buttons, {.folder = L"Clipboard"}, pickedStyle(), 96, 225, breaking);
    CHECK(large.buttons[0].wordsPlace.width() > 9 * large.fontSize / 2);
}

}  // namespace

int main() {
    showsExactlyWindowsOwnFive();
    alwaysShowsWhereSnipsGo();
    offersEverythingInTheHeightOfWindows();
    leavesNoGaps();
    thePanelStaysStill();
    eachPartOfThePanelCanGo();
    saysOnlyWhereItIs();
    givesTheFolderItsWholeName();
    return snip::test::checkResult();
}
