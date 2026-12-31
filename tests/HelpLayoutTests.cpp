#include "Check.h"
#include "core/Settings.h"
#include "theme/Look.h"
#include "ui/HelpLayout.h"
#include "ui/TipLayout.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::ui;

namespace {

// About as wide as letters are, broken anywhere.
Size measure(std::wstring_view words, int fontSize, int width) {
    const int letter = std::max(1, fontSize / 2);
    const int perLine = std::max(1, width / letter);
    const int length = static_cast<int>(words.size());
    const int lines = std::max(1, (length + perLine - 1) / perLine);
    return {std::min(length, perLine) * letter, lines * fontSize * 4 / 3};
}

const std::vector<KeyMeaning> Keys{{L"R", Text::AgainHelp}, {L"1 to 9", Text::NumberHelp}, {L"E", Text::ExplorerHelp}};

struct Shown {
    ToolbarLayout toolbar;
    Rect toolbarPlace;
    HelpLayout help;
};

Shown shown(const Settings& settings, const Rect& screen, unsigned dpi, int textPercent) {
    Shown it{.toolbar = layOutToolbar(toolbarButtons(settings, false), {}, pickedStyle(), dpi, textPercent, measure), .toolbarPlace = {}, .help = {}};
    const int left = screen.left + (screen.width() - it.toolbar.size.width) / 2;
    it.toolbarPlace = {left, screen.top + it.toolbar.fromTop, left + it.toolbar.size.width, screen.top + it.toolbar.fromTop + it.toolbar.size.height};
    it.help = layOutHelp({.toolbar = it.toolbar, .toolbarPlace = it.toolbarPlace, .screen = screen, .gifKeys = L"Win+Shift+G", .keys = Keys, .dpi = dpi, .textPercent = textPercent}, measure);
    return it;
}

std::wstring wordsBeside(const HelpLayout& help, int x) {
    const auto found = std::ranges::find_if(help.lines, [&](const Rect& line) { return line.left == x && line.width() < line.height(); });
    const auto beside = found == help.lines.end() ? help.words.end()
                                                  : std::ranges::find_if(help.words, [&](const HelpLayout::Words& each) {
                                                        return each.place.top < found->bottom && each.place.bottom > found->bottom &&
                                                               (each.place.right <= x ? x - each.place.right : each.place.left - x) < 30;
                                                    });
    return beside == help.words.end() ? std::wstring{} : beside->words;
}

void namesEachButton() {
    const Rect screen{0, 0, 1920, 1080};
    const Shown it = shown({}, screen, 96, 100);
    CHECK(it.help.words.size() == 9 + 2 + Keys.size() && it.help.keys.size() == 3 + Keys.size());
    for (const auto& button : it.toolbar.buttons) {
        const int x = it.toolbarPlace.left + (button.place.left + button.place.right) / 2 - it.help.place.left;
        CHECK(button.button == ToolbarButton::Folder || wordsBeside(it.help, x) == nameOf(button));
    }
    CHECK(it.help.place.intersected(it.toolbarPlace).empty());  // so that the buttons stay as they are
    // With fewer buttons there is less, and no line to nowhere.
    Settings few;
    few.gifButton = few.folderButton = few.panelButton = false;
    const Shown less = shown(few, screen, 96, 100);
    CHECK(less.help.words.size() == 7 + Keys.size() && less.help.lines.size() == 14 && less.help.keys.size() == 1 + Keys.size());
}

void keepsThemApart() {
    for (const Rect& screen : {Rect{0, 0, 1920, 1080}, Rect{-1366, 200, 0, 968}, Rect{1920, 0, 5760, 2160}}) {
        for (const unsigned dpi : {96u, 120u, 144u, 192u}) {
            for (const int percent : {100, 150, 225}) {
                if (static_cast<int>(dpi) * percent * 1080 > 9600 * screen.height()) {
                    continue;  // nobody could use that screen like this
                }
                const HelpLayout help = shown({}, screen, dpi, percent).help;
                CHECK(help.place.intersected(screen) == help.place);
                std::vector<Rect> places;
                std::ranges::transform(help.words, std::back_inserter(places), &HelpLayout::Words::place);
                std::ranges::transform(help.keys, std::back_inserter(places), &HelpLayout::Key::place);
                const Rect whole{0, 0, help.place.width(), help.place.height()};
                for (std::size_t i = 0; i < places.size(); ++i) {
                    CHECK(!places[i].empty() && places[i].intersected(whole) == places[i]);
                    for (std::size_t other = i + 1; other < places.size(); ++other) {
                        CHECK(places[i].intersected(places[other]).empty());
                    }
                    CHECK(std::ranges::all_of(help.lines, [&](const Rect& line) { return line.intersected(places[i]).empty(); }));
                }
            }
        }
    }
}

void listsTheKeys() {
    const HelpLayout help = shown({}, {0, 0, 1920, 1080}, 96, 100).help;
    CHECK(help.ground.bottom + help.place.top == 1080 - 72);
    int inList = 0;
    for (const auto& key : help.keys) {
        inList += help.ground.intersected(key.place) == key.place ? 1 : 0;
    }
    CHECK(inList == static_cast<int>(Keys.size()));
    CHECK(spoken(Keys) == L"R: Take the last area again, 1 to 9: Save to a folder, E: Save to the folder open in File Explorer");
}

void pointsAtItsButton() {
    const auto tipAt = [](Point at, const Rect& screen, unsigned dpi, int percent) {
        return layOutTip({.at = at, .screen = screen, .title = Text::SeveralTitle, .words = Text::SeveralHint, .button = Text::ChooseFolder, .dpi = dpi, .textPercent = percent}, measure);
    };
    const Rect screen{0, 0, 1920, 1080};
    const TipLayout tip = tipAt({984, 49}, screen, 96, 100);
    CHECK(tip.place.left == 834 && tip.place.top == 49 && tip.place.width() == 300 && tip.beak == Point(150, 0) && tip.box.top == 9);
    CHECK(tip.partAt({834 + tip.button.left, 49 + tip.button.top}) == TipLayout::Part::Button);
    CHECK(tip.partAt({834 + tip.close.right - 1, 49 + tip.close.top}) == TipLayout::Part::Close);
    CHECK(!tip.partAt({984, 49 + tip.words.top}) && tip.isOnBox({984, 49 + tip.words.top}) && !tip.isOnBox({834, 49}));
    for (const unsigned dpi : {96u, 144u, 192u}) {
        for (const int percent : {100, 225}) {
            for (const Point at : {Point{984, 49}, Point{10, 49}, Point{1915, 49}}) {
                const TipLayout each = tipAt(at, screen, dpi, percent);
                CHECK(each.place.intersected(screen) == each.place && std::abs(each.place.left + each.beak.x - at.x) < 30);
                const Rect inside = each.box.grown(-each.line);
                CHECK(measure(each.saidWords, each.fontSize, each.words.width()).height <= each.words.height());
                CHECK(measure(each.titleWords, each.fontSize, each.title.width()).height <= each.title.height());
                for (const Rect& part : {each.title, each.words, each.button}) {
                    CHECK(!part.empty() && part.intersected(inside) == part);
                }
                CHECK(each.title.intersected(each.words).empty() && each.words.intersected(each.button).empty() && each.title.intersected(each.close).empty() &&
                      each.close.intersected(each.button).empty());
            }
        }
    }
}

void saysItBelowThePin() {
    const auto hintAt = [](const Rect& pin, const Rect& screen, unsigned dpi, int percent) {
        return layOutPinHint({.pin = pin, .screen = screen, .words = Text::FirstPin, .dpi = dpi, .textPercent = percent}, measure);
    };
    const Rect screen{0, 0, 1920, 1040};
    const PinHintLayout hint = hintAt({300, 200, 700, 500}, screen, 96, 100);
    CHECK(hint.place.left == 300 && hint.place.top == 510 && hint.fontSize == 12 && hint.line == 1);
    CHECK(hint.words.left == 13 && hint.words.top == 9 && hint.place.width() == hint.words.right + 13 && hint.place.height() == hint.words.bottom + 9);
    CHECK(hint.said == text(Text::FirstPin));
    CHECK(hintAt({300, 700, 700, 1030}, screen, 96, 100).place.bottom == 690);        // no room below it
    CHECK(hintAt({0, 0, 1920, 1080}, screen, 96, 100).place.bottom == 1030);          // nor above it
    CHECK(hintAt({1800, 200, 1900, 300}, screen, 96, 100).place.right == 1920);       // beside the edge
    CHECK(hintAt({-40, 200, 100, 300}, screen, 96, 100).place.left == 0);
    for (const Rect& where : {Rect{0, 0, 1920, 1040}, Rect{-1366, 200, 0, 928}}) {
        for (const unsigned dpi : {96u, 144u, 192u}) {
            for (const int percent : {100, 225}) {
                for (const Rect& pin : {Rect{0, 0, 40, 30}, Rect{100, 100, 900, 700}, Rect{1500, 900, 1900, 1030}, Rect{-500, -500, 3000, 3000}}) {
                    const PinHintLayout each = hintAt(pin.moved(where.left, where.top), where, dpi, percent);
                    CHECK(each.place.intersected(where) == each.place);
                    CHECK(measure(each.said, each.fontSize, each.words.width()).height <= each.words.height());
                }
            }
        }
    }
}

}  // namespace

int main() {
    namesEachButton();
    keepsThemApart();
    listsTheKeys();
    pointsAtItsButton();
    saysItBelowThePin();
    return snip::test::checkResult();
}
