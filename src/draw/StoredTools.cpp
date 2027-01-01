#include "draw/StoredTools.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

namespace snip::draw {
namespace {

// The names and numbers are what is stored, so none of them is ever used for something else.
struct Stored {
    marks::Tool tool{};
    const wchar_t* name = nullptr;
    std::uint32_t number = 0;
};
constexpr Stored Tools[] = {
    {marks::Tool::Pen, L"Pen", 1},  {marks::Tool::Highlighter, L"Highlighter", 2}, {marks::Tool::Line, L"Line", 3},    {marks::Tool::Arrow, L"Arrow", 4},
    {marks::Tool::Box, L"Box", 5},  {marks::Tool::Ellipse, L"Circle", 6},          {marks::Tool::Words, L"Text", 7},   {marks::Tool::Step, L"Numbers", 8},
    {marks::Tool::Dim, L"Dim", 9},
};
constexpr wchar_t LastTool[] = L"LastTool";
constexpr std::uint32_t NoFill = 0xFFFFFFFF;

// After the name of the tool.
constexpr std::pair<Setting, const wchar_t*> Looks[] = {
    {Setting::Color, L"Ink"}, {Setting::Thickness, L"Width"}, {Setting::Opacity, L"Opacity"}, {Setting::Corner, L"Corners"}};

int& numberIn(marks::Style& style, Setting setting) noexcept {
    switch (setting) {
        case Setting::Opacity: return style.opacity;
        case Setting::Corner: return style.corner;
        default: return style.width;
    }
}

Setting limitedAs(marks::Tool tool, Setting setting) noexcept {
    const bool isText = tool == marks::Tool::Words || tool == marks::Tool::Step;
    return isText && setting == Setting::Thickness ? Setting::TextSize : setting;
}

}  // namespace

void loadTools(DrawModel& model, const ReadValue& read) {
    for (const auto& [tool, name, number] : Tools) {
        const std::wstring of = name;
        marks::Style style = model.hand().style(tool);
        for (const auto& [setting, what] : Looks) {
            const std::optional<std::uint32_t> value = read((of + what).c_str());
            const auto [least, most] = editing::MarkLooks::limits(limitedAs(tool, setting));
            if (!value || *value > static_cast<std::uint32_t>(most) || *value < static_cast<std::uint32_t>(least)) {
                continue;
            }
            if (setting == Setting::Color) {
                style.color = *value;
            } else {
                numberIn(style, setting) = static_cast<int>(*value);
            }
        }
        if (const std::optional<std::uint32_t> fill = read((of + L"Fill").c_str())) {
            style.fill = *fill <= 0xFFFFFF ? fill : std::nullopt;
        }
        model.setStyle(tool, style);
    }
    const auto last = std::ranges::find(Tools, read(LastTool), [](const Stored& each) { return std::optional(each.number); });
    model.choose(editing::toolOf(last == std::end(Tools) ? marks::Tool::Pen : last->tool));
}

void saveTools(const DrawModel& model, const WriteValue& write) {
    for (const auto& [tool, name, number] : Tools) {
        const std::wstring of = name;
        marks::Style style = model.hand().style(tool);
        for (const auto& [setting, what] : Looks) {
            write((of + what).c_str(), setting == Setting::Color ? style.color : static_cast<std::uint32_t>(numberIn(style, setting)));
        }
        write((of + L"Fill").c_str(), style.fill.value_or(NoFill));
        if (tool == model.drewLast()) {
            write(LastTool, number);
        }
    }
}

}  // namespace snip::draw
