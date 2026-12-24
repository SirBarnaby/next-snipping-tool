#include "recorder/BarLayout.h"

#include "text/Text.h"
#include "theme/Look.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <initializer_list>
#include <string_view>

namespace snip::recorder {
namespace {

// At 100% scaling.
constexpr int Row = 40;  // the height of the bar, and both sides of a button
constexpr int Icon = 16;
constexpr int Mark = 10;
constexpr int Padding = 12;
constexpr int BesideMark = 8;
constexpr int BetweenWords = 10;
constexpr int AboveWords = 8;  // at least, and below them
constexpr int FromArea = 8;

constexpr wchar_t PauseGlyph = 0xE769;
constexpr wchar_t ResumeGlyph = 0xE768;
constexpr wchar_t StopGlyph = 0xE71A;
constexpr wchar_t CancelGlyph = 0xE711;

constexpr int Unlimited = 10000;

int widest(std::initializer_list<std::wstring_view> words, int fontSize, const ui::MeasureWords& measure) {
    int width = 0;
    for (const std::wstring_view each : words) {
        width = std::max(width, measure(each, fontSize, Unlimited).width);
    }
    return width;
}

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

BarLayout layOutBar(const BarFacts& facts, const BarSettings& settings, const ui::MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, settings.dpi); };
    BarLayout layout;
    layout.edge = px(look::LineWidth);
    layout.iconSize = px(Icon);
    layout.fontSize =
        look::scaled(look::font::Body, settings.dpi * static_cast<unsigned>(settings.textPercent) / 100);
    layout.timeWords = timeWords(facts.length);
    layout.detailWords =
        facts.paused ? std::wstring(text(Text::Paused)) : sizeWords(facts.bytes, settings.decimalPoint);
    layout.detailName = text(facts.paused ? Text::RecordingPaused : Text::GifSizeSoFar);
    layout.detailIsQuiet = !facts.paused;
    layout.markIsHollow = facts.paused;

    const int lineHeight = measure(L"0", layout.fontSize, Unlimited).height;
    const int row = std::max(px(Row), lineHeight + 2 * px(AboveWords));
    const auto inTheMiddle = [&](int left, int width, int height) {
        const int top = (row - height) / 2;
        return Rect{left, top, left + width, top + height};
    };

    // Room for the longest that each can become. All digits are equally wide.
    layout.mark = inTheMiddle(px(Padding), px(Mark), px(Mark));
    layout.time =
        inTheMiddle(layout.mark.right + px(BesideMark),
                    widest({L"00:00", layout.timeWords}, layout.fontSize, measure), lineHeight);
    const std::wstring mostKilobytes = sizeWords(std::uint64_t{99} * 1024, settings.decimalPoint);
    const std::wstring mostMegabytes = sizeWords(std::uint64_t{99} * 1024 * 1024, settings.decimalPoint);
    layout.detail = inTheMiddle(
        layout.time.right + px(BetweenWords),
        widest({mostKilobytes, mostMegabytes, L"999 KB", L"999 MB", text(Text::Paused)}, layout.fontSize, measure),
        lineHeight);

    int x = layout.detail.right + px(Padding);
    const std::array<wchar_t, 3> glyphs = {facts.paused ? ResumeGlyph : PauseGlyph, StopGlyph, CancelGlyph};
    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        layout.buttons[i] = {.button = static_cast<BarButton>(i), .place = {x, 0, x + row, row}, .glyph = glyphs[i]};
        x += row;
    }
    layout.size = {x, row};

    if (facts.cannotRecordWindow) {
        layout.messageWords = text(Text::CannotRecordWindow);
        const int left = px(Padding);
        const int width = layout.size.width - 2 * left;
        const int height = measure(layout.messageWords, layout.fontSize, width).height;
        const int second = height + px(AboveWords);
        layout.size.height += second;
        layout.message = {left, row, left + width, row + height};
        if (settings.growsUp) {
            layout.message = {left, px(AboveWords), left + width, px(AboveWords) + height};
            for (Rect* const each : {&layout.mark, &layout.time, &layout.detail, &layout.buttons[0].place,
                                     &layout.buttons[1].place, &layout.buttons[2].place}) {
                *each = each->moved(0, second);
            }
        }
    }
    return layout;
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

Point rowCorner(const BarLayout& layout, const Rect& bar) noexcept {
    return {bar.right, bar.top + layout.buttons.front().place.top};
}

Rect placeBarAt(Point corner, const BarLayout& layout, const Rect& workArea) noexcept {
    return placeInside(corner.x - layout.size.width, corner.y - layout.buttons.front().place.top, layout.size, workArea);
}

}  // namespace snip::recorder
