#include "recorder/BarLayout.h"

#include "text/Text.h"
#include "theme/AccentLine.h"
#include "theme/Look.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <numeric>
#include <string_view>
#include <utility>

namespace snip::recorder {
namespace {

// At 100% scaling.
constexpr int Row = 28;  // the height of the bar
constexpr int ButtonWidth = 34;
constexpr int Icon = 14;
constexpr int Mark = 10;
constexpr int Padding = 10;
constexpr int BesideMark = 6;
constexpr int BetweenWords = 14;
constexpr int AboveWords = 6;  // at least, and below them
constexpr int FromArea = 8;    // where the bar isn't along its line

constexpr wchar_t PauseGlyph = 0xE769;
constexpr wchar_t ResumeGlyph = 0xE768;
constexpr wchar_t StopGlyph = 0xE71A;
constexpr wchar_t CancelGlyph = 0xE711;

constexpr int Unlimited = 10000;

}  // namespace

std::wstring timeWords(Hundredths length) {
    const auto seconds = std::chrono::floor<std::chrono::seconds>(length).count();
    const std::wstring rest = std::to_wstring(seconds % 60);
    return std::to_wstring(seconds / 60) + (rest.size() < 2 ? L":0" : L":") + rest;
}

std::wstring sizeWords(std::uint64_t bytes, wchar_t decimalPoint) {
    constexpr std::array<std::wstring_view, 3> Units = {L" KB", L" MB", L" GB"};
    double amount = static_cast<double>(bytes) / 1024;
    std::size_t unit = 0;
    // 999.5 KB would be written as 1000 KB.
    while (amount >= 999.5 && unit + 1 < Units.size()) {
        amount /= 1024;
        ++unit;
    }
    const auto tenths = static_cast<std::uint64_t>(amount * 10 + 0.5);
    std::wstring words = std::to_wstring(tenths < 1000 ? tenths / 10 : static_cast<std::uint64_t>(amount + 0.5));
    if (tenths < 1000) {
        words += decimalPoint;
        words += std::to_wstring(tenths % 10);
    }
    return words.append(Units[unit]);
}

namespace {

struct Slot {
    BarLayout::Fact fact;
    int width;  // room for the longest that it can become. All digits are equally wide
};

using Widest = std::function<int(std::initializer_list<std::wstring_view>)>;

// In the order in which they matter. While it is paused there is no rate, and its slot says so.
std::vector<Slot> slotsFor(const BarFacts& facts, wchar_t decimalPoint, const Widest& widest) {
    const std::wstring_view paused = text(Text::Paused);
    const std::wstring size = sizeWords(facts.bytes, decimalPoint);
    const std::wstring rate = text(Text::RateValue, {std::to_wstring(facts.framesPerSecond)});
    const std::wstring frames = countedText(static_cast<std::size_t>(facts.frames), Text::FramesOne, Text::FramesOther);
    const std::wstring area =
        text(Text::AreaSize, {std::to_wstring(facts.area.width), std::to_wstring(facts.area.height)});
    const auto fact = [](std::wstring_view words, Text name) {
        return BarLayout::Fact{.place = {}, .words = std::wstring(words), .name = std::wstring(text(name))};
    };
    std::vector<Slot> slots = {
        {fact(size, Text::GifSizeSoFar),
         widest({sizeWords(std::uint64_t{99} << 10, decimalPoint), sizeWords(std::uint64_t{99} << 20, decimalPoint),
                 L"999 KB", L"999 MB"})},
        {facts.paused ? fact(paused, Text::RecordingPaused) : fact(rate, Text::FramesOfLate),
         widest({text(Text::RateValue, {L"50"}), paused})},
        {fact(frames, Text::FramesSoFar), widest({text(Text::FramesOther, {L"9999"}), frames})},
        {fact(area, Text::RecordedArea), widest({area})}};
    slots[1].fact.isQuiet = !facts.paused;
    return slots;
}

}  // namespace

BarLayout layOutBar(const BarFacts& facts, const BarSettings& settings, const ui::MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, settings.dpi); };
    BarLayout layout;
    layout.edge = px(look::LineWidth);
    layout.iconSize = px(Icon);
    layout.fontSize = look::scaledText(look::font::Small, settings.dpi, settings.textPercent);
    layout.timeWords = timeWords(facts.length);
    layout.markIsHollow = facts.paused;

    const auto widest = [&](std::initializer_list<std::wstring_view> words) {
        int width = 0;
        for (const std::wstring_view each : words) {
            width = std::max(width, measure(each, layout.fontSize, Unlimited).width);
        }
        return width;
    };
    const int lineHeight = measure(L"0", layout.fontSize, Unlimited).height;
    const int row = std::max(px(Row), lineHeight + 2 * px(AboveWords));
    const auto inTheMiddle = [&](int left, int width, int height) {
        const int top = (row - height) / 2;
        return Rect{left, top, left + width, top + height};
    };
    layout.mark = inTheMiddle(px(Padding), px(Mark), px(Mark));
    layout.time = inTheMiddle(layout.mark.right + px(BesideMark), widest({L"00:00", layout.timeWords}), lineHeight);

    // As many of the numbers as there is room for. One always shows, and always that it is paused.
    std::vector<Slot> slots = slotsFor(facts, settings.decimalPoint, widest);
    const int gap = px(BetweenWords);
    const int first = layout.time.right + gap;
    const int buttons = static_cast<int>(layout.buttons.size()) * px(ButtonWidth);
    const auto needed = [&] {
        return std::accumulate(slots.begin(), slots.end(), first + buttons,
                               [gap](int sum, const Slot& slot) { return sum + slot.width + gap; });
    };
    const auto fits = [&] { return settings.width == 0 || needed() <= settings.width; };
    while (slots.size() > 2 && !fits()) {
        slots.pop_back();
    }
    if (!fits()) {
        const int width = std::max(slots[0].width, slots[1].width);
        slots.erase(facts.paused ? slots.begin() : slots.begin() + 1);
        slots[0].width = width;
    }
    layout.size = {std::max(needed(), settings.width), row};
    int left = first;
    for (Slot& slot : slots) {
        slot.fact.place = inTheMiddle(left, slot.width, lineHeight);
        left = slot.fact.place.right + gap;
        layout.facts.push_back(std::move(slot.fact));
    }

    int x = layout.size.width - buttons;
    const std::array<wchar_t, 3> glyphs = {facts.paused ? ResumeGlyph : PauseGlyph, StopGlyph, CancelGlyph};
    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        layout.buttons[i] = {.button = static_cast<BarButton>(i), .place = {x, 0, x + px(ButtonWidth), row}, .glyph = glyphs[i]};
        x += px(ButtonWidth);
    }

    if (facts.cannotRecordWindow) {
        layout.messageWords = text(Text::CannotRecordWindow);
        const int inset = px(Padding);
        const int width = layout.size.width - 2 * inset;
        const int height = measure(layout.messageWords, layout.fontSize, width).height;
        const int second = height + px(AboveWords);
        layout.size.height += second;
        layout.message = {inset, row, inset + width, row + height};
        if (settings.growsUp) {
            layout.message = {inset, px(AboveWords), inset + width, px(AboveWords) + height};
            const auto lower = [second](Rect& place) { place = place.moved(0, second); };
            lower(layout.mark);
            lower(layout.time);
            std::ranges::for_each(layout.facts, lower, &BarLayout::Fact::place);
            std::ranges::for_each(layout.buttons, lower, &BarLayout::ButtonPlace::place);
        }
    }
    return layout;
}

namespace {

int lineAround(unsigned dpi) noexcept { return look::DoubleOutline::wholeWidth(look::scaled(look::LineWidth, dpi)); }

}  // namespace

BarSide sideOfBar(const Rect& area, int tallest, const Rect& workArea, unsigned dpi) noexcept {
    const int needed = tallest + lineAround(dpi);
    if (workArea.bottom - area.bottom >= needed) {
        return BarSide::Below;
    }
    return area.top - workArea.top >= needed ? BarSide::Above : BarSide::Inside;
}

int widthOfBar(BarSide side, const Rect& area, const Rect& workArea, unsigned dpi) noexcept {
    if (side == BarSide::Inside) {
        return 0;
    }
    const int line = lineAround(dpi);
    return std::max(std::min(area.right + line, workArea.right) - std::max(area.left - line, workArea.left), 0);
}

namespace {

// Whole in the work area.
Rect placeInside(int left, int top, ui::Size bar, const Rect& workArea) noexcept {
    left = std::max(std::min(left, workArea.right - bar.width), workArea.left);
    top = std::max(std::min(top, workArea.bottom - bar.height), workArea.top);
    return {left, top, left + bar.width, top + bar.height};
}

}  // namespace

Rect placeBar(BarSide side, const Rect& area, ui::Size bar, const Rect& workArea, unsigned dpi) noexcept {
    const int line = lineAround(dpi);
    int right = std::min(area.right + line, workArea.right);
    int top = area.bottom + line;
    if (side == BarSide::Above) {
        top = area.top - line - bar.height;
    } else if (side == BarSide::Inside) {
        const int gap = look::scaled(FromArea, dpi);
        right = area.right - gap;
        top = std::min(area.bottom, workArea.bottom) - gap - bar.height;
    }
    return placeInside(right - bar.width, top, bar, workArea);
}

Rect keptOn(const Rect& screen, const Rect& area) noexcept {
    return placeInside(area.left, area.top, {area.width(), area.height()}, screen);
}

Point rowCorner(const BarLayout& layout, const Rect& bar) noexcept {
    return {bar.right, bar.top + layout.buttons.front().place.top};
}

Rect placeBarAt(Point corner, const BarLayout& layout, const Rect& workArea) noexcept {
    return placeInside(corner.x - layout.size.width, corner.y - layout.buttons.front().place.top, layout.size, workArea);
}

}  // namespace snip::recorder
