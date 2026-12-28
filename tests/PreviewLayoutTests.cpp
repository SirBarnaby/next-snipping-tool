#include "Check.h"
#include "core/Saving.h"
#include "theme/Look.h"
#include "ui/PreviewLayout.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::ui;

namespace {

const Folder Usual{L"C:\\Pictures\\Screenshots", L"Screenshots"};

// Letters half as wide as they are high, broken anywhere.
Size measure(std::wstring_view words, int fontSize, int width) {
    const int letter = std::max(1, fontSize / 2);
    const int perLine = std::max(1, width / letter);
    const int length = static_cast<int>(words.size());
    const int lines = std::max(1, (length + perLine - 1) / perLine);
    return {std::min(length, perLine) * letter, lines * fontSize * 4 / 3};
}

std::vector<Card> everyCard(const std::wstring& name) {
    const Folder folder{L"D:\\" + name, name};
    std::vector<Card> cards;
    Saving saving(folder);
    const auto keep = [&] { cards.push_back(saving.card().value()); };
    (void)saving.snipTaken(1);
    keep();
    saving.choose(folder);
    for (SnipNumber number = 2; number < 14; ++number) {
        (void)saving.snipTaken(number);
        saving.saved(number);
    }
    keep();
    saving.choose({});
    keep();
    (void)saving.snipTaken(20);
    keep();
    (void)saving.snipTaken(21);
    keep();
    saving.cardClosed();
    saving.choose(folder);
    for (SnipNumber number = 30; number < 35; ++number) {
        (void)saving.snipTaken(number);
        saving.failed(number, SaveFailure::DriveGone);
    }
    keep();
    return cards;
}

// Everything lies inside the card, and nothing on top of anything else.
void checkSound(const PreviewLayout& layout) {
    const Rect card{0, 0, layout.size.width, layout.size.height};
    std::vector<Rect> places{layout.close};
    for (const auto& line : layout.lines) {
        places.push_back(line.place);
        CHECK(measure(line.words, layout.fontSize, line.place.width()).height <= line.place.height());
    }
    for (const auto& button : layout.buttons) {
        places.push_back(button.place);
        CHECK(button.glyph ? button.icon.intersected(button.place) == button.icon && !button.icon.empty()
                           : measure(button.words, layout.fontSize, button.place.width()).height <= button.place.height());
    }
    for (const Rect& extra : {layout.mark, layout.picture}) {
        if (!extra.empty()) {
            places.push_back(extra);
        }
    }
    for (std::size_t i = 0; i < places.size(); ++i) {
        CHECK(!places[i].empty());
        CHECK(places[i].intersected(card) == places[i]);
        for (std::size_t other = i + 1; other < places.size(); ++other) {
            CHECK(places[i].intersected(places[other]).empty());
        }
    }
}

void fitsWhateverComes() {
    const std::wstring longName(180, L'x');
    for (const std::wstring& name : {std::wstring(L"Client work"), std::wstring(L"R&D"), longName}) {
        for (const bool large : {false, true}) {
            for (const Card& card : everyCard(name)) {
                for (const unsigned dpi : {96u, 120u, 144u, 192u, 288u}) {
                    for (const int text : {100, 150, 225}) {
                        for (const Size snip : {Size{1920, 1080}, Size{400, 400}, Size{1, 1}, Size{3000, 4}, Size{6, 2000}}) {
                            checkSound(layOutPreview(card, snip, {dpi, text, large}, measure));
                        }
                    }
                }
            }
        }
    }
}

void leavesRoomBelowLargeText() {
    for (const Card& card : everyCard(L"Client work")) {
        const auto layout = layOutPreview(card, {300, 500}, {96, 225, false}, measure);
        CHECK(layout.picture.top >= layout.lines.back().place.bottom + look::preview::Gap);
        CHECK(layout.buttons.front().place.top >= layout.picture.bottom + look::preview::Gap);
    }
}

void keepsButtonsStillDuringASeries() {
    Saving saving(Usual);
    saving.choose(Usual);
    std::vector<Rect> places;
    for (SnipNumber number = 1; number <= 12; ++number) {
        (void)saving.snipTaken(number);
        saving.saved(number);
        const Size snip{100 + static_cast<int>(number) * 90, 900 - static_cast<int>(number) * 70};
        const auto layout = layOutPreview(saving.card().value(), snip, {}, measure);
        places.push_back(layout.buttons.front().place);
    }
    CHECK(std::ranges::all_of(places, [&](const Rect& place) { return place == places.front(); }));
}

void hasASmallButtonForAnotherFolder() {
    Saving saving(Usual);
    (void)saving.snipTaken(1);
    const auto layout = layOutPreview(saving.card().value(), {400, 300}, {}, measure);
    const auto& save = layout.buttons[0];
    const auto& elsewhere = layout.buttons[1];
    CHECK(save.button == Card::Button::SaveTo && save.glyph == 0);
    CHECK(elsewhere.button == Card::Button::SaveElsewhere && elsewhere.glyph != 0 && elsewhere.words == L"Save to another folder");
    CHECK(elsewhere.place.top == save.place.top && elsewhere.place.left == save.place.right + look::preview::Gap);
    CHECK(elsewhere.place.width() == look::preview::Button && elsewhere.place.right == layout.buttons.back().place.right);
}

void neverMakesASnipLarger() {
    Saving saving(Usual);
    (void)saving.snipTaken(1);
    const Card card = saving.card().value();
    const auto small = layOutPreview(card, {40, 30}, {}, measure).picture;
    CHECK(small.width() == 40 && small.height() == 30);
    const auto wide = layOutPreview(card, {1920, 1080}, {}, measure).picture;
    CHECK(wide.left == 0 && wide.width() == look::preview::Width);  // from edge to edge
    CHECK(wide.width() * 1080 / 1920 - wide.height() <= 1);
}

}  // namespace

int main() {
    fitsWhateverComes();
    leavesRoomBelowLargeText();
    keepsButtonsStillDuringASeries();
    hasASmallButtonForAnotherFolder();
    neverMakesASnipLarger();
    return snip::test::checkResult();
}
