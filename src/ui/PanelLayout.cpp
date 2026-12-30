#include "ui/PanelLayout.h"

#include "core/Settings.h"
#include "text/Text.h"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <utility>

namespace snip::ui {

namespace {

namespace sizes = look::panel;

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
    if (settings.panelColor) {
        result.push_back({.label = Text::PanelColor,
                          .value = colorWords(facts.color()),
                          .widest = L"#DDDDDD",
                          .hasSwatch = true});
    }
    if (settings.panelFolder) {
        result.push_back({.label = Text::PanelFolder,
                          .value = facts.folder.value_or(std::wstring(text(Text::ClipboardOnly))),
                          .widest = text(Text::ClipboardOnly)});
    }
    // The last one, so that nothing else moves when it comes.
    if (settings.panelSize) {
        result.push_back({.label = Text::PanelSize,
                          .value = facts.area ? text(Text::AreaSize, {std::to_wstring(facts.area->width), std::to_wstring(facts.area->height)})
                                              : std::wstring{},
                          .widest = L"00000 x 00000"});
    }
    return result;
}

// The numbers stand in a column of their own, so they keep their place while they change.
PanelLayout layOutMinimal(const PanelFacts& facts, unsigned dpi, int textPercent, const MeasureWords& measure) {
    PanelLayout layout;
    layout.isMinimal = true;
    layout.fontSize = look::scaledText(look::font::Small, dpi, textPercent);
    const auto room = [&](std::wstring_view words) { return measure(words, layout.fontSize, 10000); };
    const bool isLong = std::min(facts.position.x, facts.position.y) < 0 || std::max(facts.position.x, facts.position.y) >= 10000;
    const Size numbers = room(isLong ? L"-00000" : L"0000");
    const int letters = std::max(room(text(Text::Across)).width, room(text(Text::Down)).width);
    const int start = look::EdgeWidth;  // the edge of the letters needs it
    const int value = start + letters + layout.fontSize / 2;
    int y = start;
    for (const auto& [letter, number] : {std::pair{Text::Across, facts.position.x}, std::pair{Text::Down, facts.position.y}}) {
        layout.rows.push_back({.label = {start, y, start + letters, y + numbers.height},
                               .labelWords = std::wstring(text(letter)),
                               .swatch = {},
                               .swatchColor = {},
                               .value = {value, y, value + numbers.width, y + numbers.height},
                               .valueWords = std::to_wstring(number)});
        y += numbers.height;
    }
    layout.size = {value + numbers.width + start, y + start};
    layout.inside = {0, 0, layout.size.width, layout.size.height};
    return layout;
}

}  // namespace

std::wstring colorWords(look::Color color) {
    wchar_t words[8]{};
    std::swprintf(words, std::size(words), L"#%02X%02X%02X", color.red, color.green, color.blue);
    return words;
}

PanelLayout layOutPanel(const Settings& settings, const PanelFacts& facts, unsigned dpi, int textPercent,
                        const MeasureWords& measure) {
    if (settings.panelMinimal) {
        return layOutMinimal(facts, dpi, textPercent, measure);
    }
    const auto px = [&](int size) { return look::scaled(size, dpi); };
    const int line = px(look::LineWidth);
    const int padding = px(sizes::Padding);
    const int gap = px(sizes::Gap);
    const int cell = settings.panelMagnifier ? px(sizes::Cell) : 0;
    const int magnifier = cell * PanelFacts::Side;

    PanelLayout layout;
    layout.fontSize = look::scaledText(look::font::Small, dpi, textPercent);
    std::vector<Fact> shown = factsToShow(settings, facts);
    const auto room = [&](std::wstring_view words) { return measure(words, layout.fontSize, 10000); };
    int labels = 0;
    int values = 0;
    for (const Fact& fact : shown) {
        labels = std::max(labels, room(text(fact.label)).width);
        values = std::max(values, room(fact.widest).width);
    }
    const int swatch = layout.fontSize * 3 / 4;  // as high as a capital letter
    const int rowHeight = room(L"0").height;
    // The swatch stands before its value, so all values start behind the room for it.
    const int swatchRoom = settings.panelColor ? swatch + layout.fontSize * 5 / 12 : 0;
    const int rowsWidth = shown.empty() ? 0 : labels + gap + swatchRoom + values;

    const int start = line + padding;
    const auto heightWith = [&](std::size_t rows) {
        const int count = static_cast<int>(rows);
        return 2 * start + magnifier + (count == 0 ? 0 : (magnifier > 0 ? gap : 0) + count * rowHeight + (count - 1) * px(sizes::BetweenRows));
    };
    const std::size_t sometime = shown.size();
    std::erase_if(shown, [](const Fact& fact) { return fact.value.empty(); });
    if (shown.empty() && magnifier == 0) {
        return layout;
    }
    layout.comes = heightWith(sometime) - heightWith(shown.size());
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
        layout.middle = look::doubleOutlineAround(layout.cells[layout.cells.size() / 2].place, line);
        y += magnifier + gap;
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
    layout.size = {contentWidth + 2 * start, heightWith(shown.size())};
    layout.inside = {line, line, layout.size.width - line, layout.size.height - line};
    return layout;
}

}  // namespace snip::ui
