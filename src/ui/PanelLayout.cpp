#include "ui/PanelLayout.h"

#include "core/Settings.h"
#include "text/Text.h"
#include "theme/AccentLine.h"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace snip::ui {

namespace {

namespace sizes = look::panel;

std::wstring hexadecimal(look::Color color) {
    wchar_t words[8]{};
    std::swprintf(words, std::size(words), L"#%02X%02X%02X", color.red, color.green, color.blue);
    return words;
}

struct Fact {
    Text label;
    std::wstring value;
    std::wstring_view widest;  // as much room as it can ever need
    bool hasSwatch = false;
};

std::vector<Fact> factsToShow(const Settings& settings, const PanelFacts& facts) {
    std::vector<Fact> result;
    if (settings.panelPosition) {
        result.push_back({.label = Text::PanelPosition,
                          .value = std::to_wstring(facts.position.x) + L", " + std::to_wstring(facts.position.y),
                          .widest = L"-00000, -00000"});
    }
    if (settings.panelSize) {
        result.push_back({.label = Text::PanelSize,
                          // Without an area it is 0 x 0, because an empty line looks broken.
                          .value = text(Text::AreaSize, {std::to_wstring(facts.area ? facts.area->width : 0),
                                                         std::to_wstring(facts.area ? facts.area->height : 0)}),
                          .widest = L"00000 x 00000"});
    }
    if (settings.panelColor) {
        result.push_back({.label = Text::PanelColor,
                          .value = hexadecimal(facts.color()),
                          .widest = L"#DDDDDD",
                          .hasSwatch = true});
    }
    if (settings.panelFolder) {
        result.push_back({.label = Text::PanelFolder,
                          .value = facts.folder.value_or(std::wstring(text(Text::ClipboardOnly))),
                          .widest = text(Text::ClipboardOnly)});
    }
    return result;
}

}  // namespace

PanelLayout layOutPanel(const Settings& settings, const PanelFacts& facts, unsigned dpi, int textPercent,
                        const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, dpi); };
    const int line = px(look::LineWidth);
    const int padding = px(sizes::Padding);
    const int gap = px(sizes::Gap);
    const int cell = settings.panelMagnifier ? px(sizes::Cell) : 0;
    const int magnifier = cell * PanelFacts::Side;

    PanelLayout layout;
    layout.fontSize = look::scaledText(look::font::Small, dpi, textPercent);
    const std::vector<Fact> shown = factsToShow(settings, facts);
    if (shown.empty() && magnifier == 0) {
        return layout;
    }
    const auto room = [&](std::wstring_view words) { return measure(words, layout.fontSize, 10000); };
    int labels = 0;
    int values = 0;
    for (const Fact& fact : shown) {
        labels = std::max(labels, room(text(fact.label)).width);
        values = std::max(values, room(fact.widest).width);
    }
    const int swatch = px(sizes::Swatch);
    const int rowHeight = room(L"0").height;
    // The swatch stands before its value, so all values start behind the room for it.
    const int swatchRoom = settings.panelColor ? swatch + gap / 2 : 0;
    const int rowsWidth = shown.empty() ? 0 : labels + gap + swatchRoom + values;

    const int start = line + padding;
    const int contentWidth = std::max(magnifier, rowsWidth);
    int y = start;
    if (magnifier > 0) {
        layout.cells.reserve(facts.pixels.size());
        const int left = start + (contentWidth - magnifier) / 2;
        for (int row = 0; row < PanelFacts::Side; ++row) {
            for (int column = 0; column < PanelFacts::Side; ++column) {
                const Rect place{left + column * cell, y + row * cell, left + (column + 1) * cell, y + (row + 1) * cell};
                layout.cells.push_back(
                    {.place = place, .color = facts.pixels[static_cast<std::size_t>(row * PanelFacts::Side + column)]});
            }
        }
        const auto frame = look::outlineAround(layout.cells[layout.cells.size() / 2].place, line).line;
        layout.middle.assign(frame.begin(), frame.end());
        y += magnifier + (shown.empty() ? 0 : gap);
    }
    for (const Fact& fact : shown) {
        const int value = start + labels + gap + swatchRoom;
        PanelLayout::Row row{.label = {start, y, start + labels, y + rowHeight},
                             .labelWords = std::wstring(text(fact.label)),
                             .value = {value, y, start + contentWidth, y + rowHeight},
                             .valueWords = fact.value};
        if (fact.hasSwatch) {
            const int top = y + (rowHeight - swatch) / 2;
            row.swatch = {value - swatchRoom, top, value - swatchRoom + swatch, top + swatch};
            row.swatchColor = facts.color();
        }
        layout.rows.push_back(std::move(row));
        y += rowHeight + px(sizes::BetweenRows);
    }
    if (!shown.empty()) {
        y -= px(sizes::BetweenRows);
    }
    layout.size = {contentWidth + 2 * start, y + start};
    layout.inside = {line, line, layout.size.width - line, layout.size.height - line};
    return layout;
}

}  // namespace snip::ui
