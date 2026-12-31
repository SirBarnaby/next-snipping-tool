#include "Check.h"
#include "recorder/BarLayout.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <random>
#include <string>
#include <vector>

using namespace snip::recorder;
using snip::Point;
using snip::Rect;
using snip::ui::Size;

namespace {

// Digits are as wide as each other, letters a little wider, and long lines break.
Size measure(std::wstring_view words, int fontSize, int width) {
    int length = 0;
    for (const wchar_t letter : words) {
        length += letter >= L'0' && letter <= L'9' ? fontSize / 2 : letter == L':' ? fontSize / 4 : fontSize * 2 / 3;
    }
    const int lines = (length + width - 1) / width;
    return {std::min(length, width), std::max(lines, 1) * fontSize * 4 / 3};
}

constexpr Hundredths seconds(int count) { return Hundredths{count * 100}; }

void readsTimeAndSizeAsPeopleDo() {
    CHECK(timeWords(Hundredths{0}) == L"0:00");
    CHECK(timeWords(Hundredths{399}) == L"0:03");
    CHECK(timeWords(seconds(60)) == L"1:00");
    CHECK(timeWords(seconds(75 * 60 + 12)) == L"75:12");
    CHECK(timeWords(seconds(600 * 60)) == L"600:00");

    CHECK(sizeWords(0, L'.') == L"0.0 KB");
    CHECK(sizeWords(13'926, L'.') == L"13.6 KB");
    CHECK(sizeWords(13'926, L',') == L"13,6 KB");
    CHECK(sizeWords(99 * 1024 + 972, L'.') == L"99.9 KB");
    CHECK(sizeWords(99 * 1024 + 1000, L'.') == L"100 KB");  // not 99.10 or 100.0
    CHECK(sizeWords(999 * 1024, L'.') == L"999 KB");
    CHECK(sizeWords(1'023'500, L'.') == L"1.0 MB");  // never 1000 KB
    CHECK(sizeWords(std::uint64_t{206} << 20, L'.') == L"206 MB");
    CHECK(sizeWords(std::uint64_t{3} << 30, L'.') == L"3.0 GB");
}

std::vector<Rect> placesIn(const BarLayout& layout) {
    std::vector<Rect> places{layout.mark, layout.time};
    std::ranges::transform(layout.facts, std::back_inserter(places), &BarLayout::Fact::place);
    std::ranges::transform(layout.buttons, std::back_inserter(places), &BarLayout::ButtonPlace::place);
    return places;
}

std::vector<std::wstring> wordsIn(const BarLayout& layout) {
    std::vector<std::wstring> words;
    std::ranges::transform(layout.facts, std::back_inserter(words), &BarLayout::Fact::words);
    return words;
}

bool sameFirstRow(const BarLayout& a, const BarLayout& b) { return a.size.width == b.size.width && placesIn(a) == placesIn(b); }

bool hasRoomForItsWords(const BarLayout& layout) {
    const auto fits = [&](std::wstring_view words, const Rect& place) {
        const Size size = measure(words, layout.fontSize, 10000);
        return size.width <= place.width() && size.height <= place.height();
    };
    return fits(layout.timeWords, layout.time) &&
           std::ranges::all_of(layout.facts, [&](const BarLayout::Fact& fact) { return fits(fact.words, fact.place); });
}

constexpr Size Area{640, 360};

void neverJumps() {
    for (const unsigned dpi : {96U, 120U, 144U, 192U, 288U}) {
        for (const int percent : {100, 150, 225}) {
            const BarSettings settings{.dpi = dpi, .textPercent = percent};
            const BarLayout start = layOutBar({.area = Area}, settings, measure);
            for (const int length : {9, 59, 60, 599, 600, 3599, 3600, 5999}) {
                std::uint64_t bytes = 800;
                for (int i = 0; i < 70; ++i, bytes = bytes * 5 / 4) {
                    const BarLayout later = layOutBar({.length = seconds(length), .bytes = bytes, .frames = i * 144,
                                                       .framesPerSecond = i % 51, .area = Area}, settings, measure);
                    CHECK(sameFirstRow(later, start) && hasRoomForItsWords(later));
                }
            }
            const BarLayout paused = layOutBar({.area = Area, .paused = true}, settings, measure);
            CHECK(sameFirstRow(paused, start) && paused.size.height == start.size.height);
            CHECK(paused.markIsHollow && paused.buttons[0].glyph != start.buttons[0].glyph);

            // At 100 minutes it grows once, and the buttons stay as far from its right side.
            const BarLayout longer = layOutBar({.length = seconds(6000), .area = Area}, settings, measure);
            const int grown = longer.size.width - start.size.width;
            CHECK(grown > 0 && longer.buttons[0].place == start.buttons[0].place.moved(grown, 0));
            CHECK(hasRoomForItsWords(longer));
        }
    }
}

using Words = std::vector<std::wstring>;

void saysHowItGoes() {
    const BarFacts facts{.length = seconds(12), .bytes = 13'926, .frames = 1, .framesPerSecond = 15, .area = Area};
    const BarLayout layout = layOutBar(facts, {}, measure);
    CHECK(layout.timeWords == L"0:12");
    CHECK(wordsIn(layout) == Words({L"13.6 KB", L"15 fps", L"1 frame", L"640 x 360"}));
    CHECK(std::ranges::all_of(layout.facts, &BarLayout::Fact::isQuiet));
    CHECK(layout.facts[0].name == L"GIF size so far" && layout.facts[1].name == L"Frames in the last second");

    BarFacts paused = facts;
    paused.paused = true;
    paused.frames = 240;
    const BarLayout still = layOutBar(paused, {}, measure);
    CHECK(wordsIn(still) == Words({L"13.6 KB", L"Paused", L"240 frames", L"640 x 360"}));
    CHECK(!still.facts[1].isQuiet && still.facts[1].name == L"Recording paused" && still.facts[2].isQuiet);
}

// As wide as the area. What has no room there goes, the least important first, but never the buttons,
// the time, and that it is paused.
void fitsTheWidth() {
    BarFacts facts{.bytes = 13'926, .frames = 240, .framesPerSecond = 15, .area = Area};
    const int all = layOutBar(facts, {}, measure).size.width;
    std::size_t before = 1;
    for (int width = 60; width < all + 300; ++width) {
        facts.paused = false;
        const BarLayout layout = layOutBar(facts, {.width = width}, measure);
        CHECK(layout.size.width >= width && layout.facts.size() >= before);
        CHECK(layout.facts.size() == 1 || layout.size.width == width);
        CHECK(layout.facts[0].words == L"13.6 KB" && hasRoomForItsWords(layout));
        CHECK(layout.buttons.back().place.right == layout.size.width);
        CHECK(layout.facts.back().place.right < layout.buttons.front().place.left);
        before = layout.facts.size();

        facts.paused = true;
        const BarLayout paused = layOutBar(facts, {.width = width}, measure);
        CHECK(sameFirstRow(paused, layout) && hasRoomForItsWords(paused));
        CHECK(paused.facts[paused.facts.size() > 1 ? 1 : 0].words == L"Paused");
    }
    CHECK(before == 4 && layOutBar(facts, {.width = 60}, measure).facts.size() == 1);
    CHECK(layOutBar(facts, {.width = all}, measure).facts.size() == 4 && layOutBar(facts, {.width = all - 1}, measure).facts.size() == 3);
}

void hasRoomForEverything() {
    for (const unsigned dpi : {96U, 120U, 144U, 192U, 288U}) {
        for (const int percent : {100, 225}) {
            for (const bool message : {false, true}) {
                for (const bool growsUp : {false, true}) {
                    const BarLayout layout =
                        layOutBar({.area = Area, .cannotRecordWindow = message},
                                  {.dpi = dpi, .textPercent = percent, .growsUp = growsUp}, measure);
                    std::vector<Rect> parts = placesIn(layout);
                    CHECK(parts.size() == 9);
                    for (const auto& button : layout.buttons) {
                        CHECK(button.place.width() >= static_cast<int>(34 * dpi / 96));
                        CHECK(button.place.height() >= static_cast<int>(28 * dpi / 96));
                    }
                    if (message) {
                        parts.push_back(layout.message);
                        CHECK(measure(layout.messageWords, layout.fontSize, layout.message.width()).height ==
                              layout.message.height());
                    }
                    const Rect whole{0, 0, layout.size.width, layout.size.height};
                    for (std::size_t i = 0; i < parts.size(); ++i) {
                        CHECK(!parts[i].empty() && parts[i].intersected(whole) == parts[i]);
                        for (std::size_t j = 0; j < i; ++j) {
                            CHECK(parts[i].intersected(parts[j]).empty());
                        }
                    }
                    CHECK(message ? (layout.message.top < layout.time.top) == growsUp : layout.message.empty());
                }
            }
        }
    }
    const BarLayout plain = layOutBar({}, {}, measure);
    CHECK(plain.size.height == 28 && plain.mark.width() == 10);
}

constexpr Rect Work{0, 0, 1920, 1040};  // a taskbar of 40 at the bottom

Rect placed(const Rect& area, Size bar, const Rect& work = Work, unsigned dpi = 96) {
    return placeBar(sideOfBar(area, bar.height, work, dpi), area, bar, work, dpi);
}

// The line around the area is 3 pixels wide.
void liesAlongTheArea() {
    constexpr Size Bar{280, 28};
    CHECK(placed({500, 300, 900, 700}, Bar) == Rect(623, 703, 903, 731));
    CHECK(placed({500, 300, 900, 1009}, Bar) == Rect(623, 1012, 903, 1040));  // just fits
    CHECK(placed({500, 300, 900, 1010}, Bar) == Rect(623, 269, 903, 297));    // above
    CHECK(placed({500, 30, 900, 1020}, Bar) == Rect(612, 984, 892, 1012));    // inside
    CHECK(placed({0, 0, 1920, 1080}, Bar) == Rect(1632, 1004, 1912, 1032));   // full screen, over the taskbar
    CHECK(placed({0, 300, 100, 400}, Bar) == Rect(0, 403, 280, 431));         // too narrow, at the left
    CHECK(placed({500, 300, 900, 700}, Bar, Work, 192) == Rect(624, 704, 904, 732));

    CHECK(widthOfBar(BarSide::Below, {500, 300, 900, 700}, Work, 96) == 406);
    CHECK(widthOfBar(BarSide::Above, {500, 300, 900, 700}, Work, 192) == 408);
    CHECK(widthOfBar(BarSide::Below, {0, 300, 1919, 700}, Work, 96) == 1920);  // the line is cut off there, too
    CHECK(widthOfBar(BarSide::Inside, {500, 30, 900, 1020}, Work, 96) == 0);
    CHECK(widthOfBar(BarSide::Below, {100, 300, 900, 700}, {200, 0, 1920, 1080}, 96) == 703);  // the taskbar is at the left
}

// With the message the bar is taller. It grows away from the area, and its buttons stay put.
void staysOnItsSide() {
    constexpr Rect Low{500, 300, 900, 980};
    const auto rowOnScreen = [&](bool message) {
        const BarSettings settings{.growsUp = true, .width = widthOfBar(BarSide::Above, Low, Work, 96)};
        const int tallest = layOutBar({.cannotRecordWindow = true}, settings, measure).size.height;
        const BarSide side = sideOfBar(Low, tallest, Work, 96);
        CHECK(side == BarSide::Above);
        const BarLayout layout = layOutBar({.cannotRecordWindow = message}, settings, measure);
        const Rect bar = placeBar(side, Low, layout.size, Work, 96);
        return layout.buttons[1].place.moved(bar.left, bar.top);
    };
    CHECK(rowOnScreen(false) == rowOnScreen(true));
}

void keepsTheAreaOnItsScreen() {
    constexpr Rect Screen{-1280, 200, 0, 920};
    CHECK(keptOn(Screen, {-900, 300, -500, 600}) == Rect(-900, 300, -500, 600));
    CHECK(keptOn(Screen, {-300, 100, 100, 400}) == Rect(-400, 200, 0, 500));
    CHECK(keptOn(Screen, {-5000, 5000, -4600, 5300}) == Rect(-1280, 620, -880, 920));
}

// Dragged somewhere, the buttons stay where they are, whichever way the message grows and however wide
// the bar gets.
void staysWhereItWasDragged() {
    const auto buttonsAt = [&](Point corner, bool message, bool growsUp, int length) {
        const BarLayout layout = layOutBar({.length = seconds(length), .cannotRecordWindow = message}, {.growsUp = growsUp}, measure);
        const Rect bar = placeBarAt(corner, layout, Work);
        CHECK(bar.intersected(Work) == bar && rowCorner(layout, bar) == corner);
        return layout.buttons.back().place.moved(bar.left, bar.top);
    };
    constexpr Point Corner{1500, 600};
    const Rect cancel = buttonsAt(Corner, false, false, 5);
    CHECK(cancel.right == Corner.x && cancel.top == Corner.y);
    CHECK(buttonsAt(Corner, true, false, 5) == cancel && buttonsAt(Corner, true, true, 5) == cancel);
    CHECK(buttonsAt(Corner, false, false, 60 * 100) == cancel);

    const BarLayout layout = layOutBar({}, {}, measure);
    const Rect far = placeBarAt({-3000, 9000}, layout, Work);
    CHECK(far.left == Work.left && far.bottom == Work.bottom && far.width() == layout.size.width);
}

// Whatever the area, the screen, its scaling and its taskbar.
void alwaysLiesWholeOnItsScreen() {
    std::mt19937 numbers(3);
    const auto below = [&](int limit) { return static_cast<int>(numbers() % static_cast<unsigned>(limit)); };
    for (int round = 0; round < 20'000; ++round) {
        const Rect screen = Rect{0, 0, 1024 + below(3000), 768 + below(1500)}.moved(below(6000) - 4000, below(3000) - 2000);
        Rect work = screen;
        const int taskbar = 40 + below(80);
        switch (below(4)) {
            case 0: work.left += taskbar; break;
            case 1: work.top += taskbar; break;
            case 2: work.right -= taskbar; break;
            default: work.bottom -= taskbar; break;
        }
        const int left = screen.left + below(screen.width() - 1);
        const int top = screen.top + below(screen.height() - 1);
        const Rect area{left, top, left + 1 + below(screen.right - left), top + 1 + below(screen.bottom - top)};
        const Size bar{250 + below(600), 40 + below(200)};
        const Rect place = placed(area, bar, work, 96 + static_cast<unsigned>(below(5)) * 48);
        CHECK(place.intersected(work) == place && place.width() == bar.width && place.height() == bar.height);
        const BarSide side = sideOfBar(area, bar.height, work, 96);
        CHECK(side == BarSide::Inside || placeBar(side, area, bar, work, 96).intersected(area).empty());
    }
}

}  // namespace

int main() {
    readsTimeAndSizeAsPeopleDo();
    neverJumps();
    saysHowItGoes();
    fitsTheWidth();
    hasRoomForEverything();
    liesAlongTheArea();
    keepsTheAreaOnItsScreen();
    staysOnItsSide();
    staysWhereItWasDragged();
    alwaysLiesWholeOnItsScreen();
    return snip::test::checkResult();
}
