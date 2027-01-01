#include "Check.h"
#include "core/Saving.h"
#include "theme/Look.h"
#include "ui/PreviewLayout.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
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

// Everything lies inside the card, and nothing on top of anything else but the picture.
void checkSound(const PreviewLayout& layout) {
    const Rect card{0, 0, layout.size.width, layout.size.height};
    std::vector<Rect> places;
    const auto isIn = [](const Rect& inner, const Rect& outer) { return inner.intersected(outer) == inner; };
    for (const auto& line : layout.lines) {
        places.push_back(line.place);
        CHECK(measure(line.words, layout.fontSize, line.place.width()).height <= line.place.height());
        CHECK(!layout.isOnPicture || isIn(line.place, layout.label.empty() ? layout.above : layout.label));
    }
    for (const auto& button : layout.buttons) {
        places.push_back(button.place);
        CHECK(button.glyph ? isIn(button.icon, button.place) && !button.icon.empty()
                           : measure(button.words, layout.fontSize, button.place.width()).height <= button.place.height());
        CHECK(!layout.isOnPicture || isIn(button.place, layout.below));
    }
    for (const Rect& extra : {layout.mark, layout.close, layout.isOnPicture ? Rect{} : layout.picture}) {
        if (!extra.empty()) {
            places.push_back(extra);
        }
    }
    CHECK(isIn(layout.picture, card) && isIn(layout.above, card) && isIn(layout.below, card) && isIn(layout.label, card));
    CHECK(layout.above.intersected(layout.below).empty());
    for (std::size_t i = 0; i < places.size(); ++i) {
        CHECK(!places[i].empty());
        CHECK(isIn(places[i], card));
        for (std::size_t other = i + 1; other < places.size(); ++other) {
            CHECK(places[i].intersected(places[other]).empty());
        }
    }
}

void fitsWhateverComes() {
    const std::wstring longName(180, L'x');
    for (const std::wstring& name : {std::wstring(L"Client work"), std::wstring(L"R&D"), longName}) {
        for (const auto& [likeWindows, isOpen] : {std::pair{true, true}, std::pair{false, false}, std::pair{false, true}}) {
            for (const Card& card : everyCard(name)) {
                for (const unsigned dpi : {96u, 120u, 144u, 192u, 288u}) {
                    for (const int text : {100, 150, 225}) {
                        for (const Size snip : {Size{1920, 1080}, Size{400, 400}, Size{1, 1}, Size{3000, 4}, Size{6, 2000}}) {
                            checkSound(layOutPreview(card, snip, {dpi, text, likeWindows, isOpen}, measure));
                        }
                    }
                }
            }
        }
    }
}

void leavesRoomBelowLargeText() {
    for (const Card& card : everyCard(L"Client work")) {
        const auto layout = layOutPreview(card, {300, 500}, {96, 225, true}, measure);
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
        const auto layout = layOutPreview(saving.card().value(), snip, {.isOpen = true}, measure);
        places.push_back(layout.buttons.front().place.moved(0, -layout.size.height));  // its lower edge is what stays
    }
    CHECK(std::ranges::all_of(places, [&](const Rect& place) { return place == places.front(); }));
}

void hasASmallButtonForAnotherFolder() {
    Saving saving(Usual);
    (void)saving.snipTaken(1);
    const auto layout = layOutPreview(saving.card().value(), {400, 300}, {.likeWindows = true}, measure);
    const auto& save = layout.buttons[0];
    const auto& elsewhere = layout.buttons[1];
    CHECK(save.button == Card::Button::SaveTo && save.glyph == 0);
    CHECK(elsewhere.button == Card::Button::SaveElsewhere && elsewhere.glyph != 0 && elsewhere.words == L"Save to another folder");
    CHECK(elsewhere.place.top == save.place.top && elsewhere.place.left == save.place.right + look::preview::Gap);
    CHECK(elsewhere.place.width() == look::preview::Button && elsewhere.place.right == layout.buttons.back().place.right);
}

void isOnlyThePictureUntilItIsPointedAt() {
    Saving saving(Usual);
    (void)saving.snipTaken(1);
    const Card copied = saving.card().value();
    const auto rest = layOutPreview(copied, {1920, 1080}, {}, measure);
    const auto open = layOutPreview(copied, {1920, 1080}, {.isOpen = true}, measure);
    CHECK((rest.size == Size{364, 205} && rest.picture == Rect{0, 0, 364, 205} && open.size == rest.size && open.picture == rest.picture));
    CHECK(rest.buttons.empty() && rest.close.empty() && rest.above.empty() && rest.below.empty());
    CHECK(rest.label.left == 0 && rest.label.bottom == 205 && rest.label.width() < 100 && rest.lines[0].words == L"Copied");
    CHECK(open.label.empty() && open.above.height() == 40 && open.below.height() == 48 && !open.close.empty());
    // Five icons that share the strip
    CHECK(open.buttons.size() == 5 && open.buttons.back().button == Card::Button::More && std::ranges::all_of(open.buttons, [](const auto& each) { return each.glyph != 0 && each.place.height() == 40; }));
    CHECK(open.buttons.front().place.left == 4 && open.buttons.back().place.right == 360);
    CHECK(std::abs(open.buttons[0].place.width() - open.buttons[4].place.width()) <= 1);
    CHECK(layOutPreview(copied, {1000, 4000}, {}, measure).size.height == 260);  // never higher

    // One that is too low for the label, and grows upward for the strips.
    const auto low = layOutPreview(copied, {1920, 160}, {}, measure);
    CHECK(low.label.top == low.picture.bottom && low.label.width() == 364 && low.size.height == low.picture.height() + low.label.height());
    const auto lowOpen = layOutPreview(copied, {1920, 160}, {.isOpen = true}, measure);
    CHECK(lowOpen.picture.top >= lowOpen.above.bottom && lowOpen.picture.bottom <= lowOpen.below.top);
    const auto middle = layOutPreview(copied, {364, 100}, {}, measure);
    const auto middleOpen = layOutPreview(copied, {364, 100}, {.isOpen = true}, measure);
    CHECK(middle.size.height == 100 && middleOpen.size.height == 148 && middleOpen.picture == middle.picture.moved(0, 48));
    CHECK(!placeOfPlay(middleOpen, 96).empty() && placeOfPlay(middleOpen, 96).intersected(middleOpen.below).empty());

    // No icon says "Stop saving", so it has its words, and twice the room.
    saving.choose(Usual);
    (void)saving.snipTaken(2);
    saving.saved(2);
    const auto series = layOutPreview(saving.card().value(), {1920, 1080}, {.isOpen = true}, measure);
    CHECK(series.buttons.size() == 5 && series.buttons[0].glyph == 0 && series.buttons[0].words == L"Stop saving" && !series.mark.empty());
    CHECK(series.buttons[1].button == Card::Button::Move && series.buttons[0].place.width() > 105 && series.buttons[1].place.width() < 60);
    CHECK(!isForItsButtons(copied) && !isForItsButtons(saving.card().value()));
    saving.choose({});
    CHECK(isForItsButtons(saving.card().value()));  // Undo
    // Longer words in a large size get a row of their own.
    for (SnipNumber number = 3; number < 6; ++number) {
        (void)saving.snipTaken(number);
    }
    const auto large = layOutPreview(saving.card().value(), {1920, 1080}, {96, 225, false, true}, measure);
    CHECK(large.buttons.size() == 4 && large.buttons[0].words == L"Save these 3 too");
    CHECK(large.buttons[0].place.bottom < large.buttons[1].place.top && large.buttons[1].place.top == large.buttons[2].place.top);
}

// What somebody sees first, right after setup. It is about no snip.
void welcomesSomeoneNew() {
    const Card card = welcomeCard(L"Win+Shift+S");
    CHECK(card.lines == std::vector<std::wstring>({L"Press Win+Shift+S to take a snip", L"It's on the clipboard right away."}));
    CHECK(card.staysOpen && isForItsButtons(card));
    for (const bool likeWindows : {false, true}) {
        const auto layout = layOutPreview(card, {}, {.likeWindows = likeWindows}, measure);
        CHECK(!layout.isOnPicture && layout.appIcon == Rect(12, 12, 44, 44) && layout.lines[0].place.left == 56 && layout.lines[0].place.top == 12);
        CHECK(!layout.lines[0].quiet && layout.lines[1].quiet && layout.lines[1].place.top >= layout.lines[0].place.bottom);
        CHECK(layout.buttons.size() == 2 && layout.buttons[0].place.top == layout.buttons[1].place.top && layout.buttons[0].glyph == 0);
        CHECK(layout.buttons[0].place.left == 12 && layout.buttons[1].place.right == 352 && layout.size == Size(364, layout.buttons[0].place.bottom + 12));
        CHECK(std::abs(layout.buttons[0].place.width() - layout.buttons[1].place.width()) <= 1);
    }
    for (const std::wstring& keys : {std::wstring(L"Win+Shift+S"), std::wstring(L"Ctrl+Alt+Shift+Page down")}) {
        for (const unsigned dpi : {96u, 120u, 144u, 192u, 288u}) {
            for (const int text : {100, 150, 225}) {
                const auto layout = layOutPreview(welcomeCard(keys), {}, {.dpi = dpi, .textPercent = text}, measure);
                checkSound(layout);
                CHECK(std::ranges::all_of(layout.lines, [&](const auto& line) { return line.place.intersected(layout.appIcon).empty(); }));
            }
        }
    }
}

// The label of the very first snip says that there is more to it. As soon as somebody points there, they see for themselves.
void saysMoreAtRest() {
    Saving saving(Usual);
    (void)saving.snipTaken(1);
    Card card = saving.card().value();
    card.atRest = L"Copied. Point here to save, pin or draw.";
    const auto rest = layOutPreview(card, {1920, 1080}, {}, measure);
    CHECK(rest.lines.size() == 1 && rest.lines[0].words == card.atRest && rest.label.width() < 364);
    CHECK(layOutPreview(card, {1920, 1080}, {.isOpen = true}, measure).lines[0].words == L"Copied");
    CHECK(layOutPreview(card, {1920, 1080}, {.likeWindows = true}, measure).lines[0].words == L"Copied");
    for (const unsigned dpi : {96u, 144u, 192u}) {
        for (const int text : {100, 150, 225}) {
            for (const Size snip : {Size{1920, 1080}, Size{364, 40}, Size{1, 1}}) {
                checkSound(layOutPreview(card, snip, {.dpi = dpi, .textPercent = text}, measure));
            }
        }
    }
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
    isOnlyThePictureUntilItIsPointedAt();
    welcomesSomeoneNew();
    saysMoreAtRest();
    neverMakesASnipLarger();
    return snip::test::checkResult();
}
