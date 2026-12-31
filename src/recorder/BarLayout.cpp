#include "recorder/BarLayout.h"

#include "text/Text.h"
#include "theme/Look.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace snip::recorder {
namespace {

// At 100% scaling.
constexpr int Row = 32;  // the height of the bar, and both sides of a button
constexpr int Icon = 16;
constexpr int Mark = 10;
constexpr int Padding = 10;
constexpr int BesideMark = 8;
constexpr int BetweenWords = 12;
constexpr int AboveWords = 6;  // at least, and below them
constexpr int Separator = 16;  // its height
constexpr int FromArea = 8;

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

// From left to right. While it is paused there is no rate, and its slot says so.
std::vector<Slot> slotsFor(const BarFacts& facts, wchar_t decimalPoint, const Widest& widest) {
    const std::wstring_view paused = text(Text::Paused);
    const std::wstring size = sizeWords(facts.bytes, decimalPoint);
    const std::wstring rate = text(Text::RateValue, {std::to_wstring(facts.framesPerSecond)});
    const std::wstring frames = countedText(static_cast<std::size_t>(facts.frames), Text::FramesOne, Text::FramesOther);
    const auto fact = [](std::wstring_view words, Text name) {
        return BarLayout::Fact{.place = {}, .words = std::wstring(words), .name = std::wstring(text(name))};
    };
    std::vector<Slot> slots = {
        {fact(size, Text::GifSizeSoFar),
         widest({sizeWords(std::uint64_t{99} << 10, decimalPoint), sizeWords(std::uint64_t{99} << 20, decimalPoint),
                 L"999 KB", L"999 MB"})},
        {facts.paused ? fact(paused, Text::RecordingPaused) : fact(rate, Text::FramesOfLate),
         widest({text(Text::RateValue, {L"50"}), paused})},
        {fact(frames, Text::FramesSoFar), widest({text(Text::FramesOther, {L"9999"}), frames})}};
    slots[1].fact.isQuiet = !facts.paused;
    return slots;
}

}  // namespace

BarLayout layOutBar(const BarFacts& facts, const BarSettings& settings, const ui::MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, settings.dpi); };
    BarLayout layout;
    layout.edge = px(look::LineWidth);
    layout.iconSize = px(Icon);
    layout.fontSize = look::scaledText(look::font::Body, settings.dpi, settings.textPercent);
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

    int x = layout.time.right;
    for (Slot& slot : slotsFor(facts, settings.decimalPoint, widest)) {
        slot.fact.place = inTheMiddle(x + px(BetweenWords), slot.width, lineHeight);
        x = slot.fact.place.right;
        layout.facts.push_back(std::move(slot.fact));
    }
    const std::array<BarLayout::ButtonPlace, 4> all = {{{.button = BarButton::MoveArea},
                                                        {.button = BarButton::PauseOrResume, .glyph = facts.paused ? ResumeGlyph : PauseGlyph},
                                                        {.button = BarButton::Stop, .glyph = StopGlyph},
                                                        {.button = BarButton::Cancel, .glyph = CancelGlyph}}};
    layout.buttons.assign(settings.canMoveArea ? all.begin() : all.begin() + 1, all.end());
    const int besideWords = px(Padding) + layout.edge + static_cast<int>(layout.buttons.size()) * px(Row);
    if (settings.room > 0 && x + besideWords > settings.room) {  // better one number less than no Cancel
        layout.facts.pop_back();
        x = layout.facts.back().place.right;
    }
    layout.separator = inTheMiddle(x + px(Padding), layout.edge, px(Separator));
    x = layout.separator.right;
    for (BarLayout::ButtonPlace& button : layout.buttons) {
        button.place = {x, 0, x + px(Row), row};
        x = button.place.right;
    }
    layout.size = {x, row};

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
            lower(layout.separator);
            std::ranges::for_each(layout.facts, lower, &BarLayout::Fact::place);
            std::ranges::for_each(layout.buttons, lower, &BarLayout::ButtonPlace::place);
        }
    }
    return layout;
}

std::vector<Rect> arrowsOn(const Rect& button, int size, int line) {
    const int middle = button.left + (button.width() - line) / 2;
    const int center = button.top + (button.height() - line) / 2;
    const int reach = (size - line) / 2;
    std::vector<Rect> parts{{middle - reach, center, middle + reach + line, center + line},
                            {middle, center - reach, middle + line, center + reach + line}};
    // From each tip back to both sides, a pixel at a time.
    const int head = (size + 4) / 8;
    for (int back = 1; back <= head; ++back) {
        const int along = reach - back;
        for (const Point& step : {Point{along, back}, Point{along, -back}, Point{-along, back}, Point{-along, -back},
                                  Point{back, along}, Point{-back, along}, Point{back, -along}, Point{-back, -along}}) {
            parts.push_back(Rect{middle, center, middle + line, center + line}.moved(step.x, step.y));
        }
    }
    return parts;
}

BarSide sideOfBar(const Rect& area, int tallest, const Rect& workArea, unsigned dpi) noexcept {
    const int needed = tallest + look::scaled(FromArea, dpi);
    if (workArea.bottom - area.bottom >= needed) {
        return BarSide::Below;
    }
    return area.top - workArea.top >= needed ? BarSide::Above : BarSide::Inside;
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
    const int gap = look::scaled(FromArea, dpi);
    int right = area.right;
    int top = area.bottom + gap;
    if (side == BarSide::Above) {
        top = area.top - gap - bar.height;
    } else if (side == BarSide::Inside) {
        right -= gap;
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
