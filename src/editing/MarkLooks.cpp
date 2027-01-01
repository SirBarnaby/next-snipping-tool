#include "editing/MarkLooks.h"

#include <algorithm>
#include <iterator>
#include <vector>

namespace snip::editing {
namespace {

using marks::Mark;
using marks::Marks;
using marks::Style;

bool isWritten(marks::Tool tool) noexcept { return tool == marks::Tool::Words || tool == marks::Tool::Step; }

// These change the picture under them.
bool isEffect(marks::Tool tool) noexcept { return tool == marks::Tool::Blur || tool == marks::Tool::Dim; }

// Whether it makes something in a color of its own.
bool isColored(marks::Tool tool) noexcept { return tool != marks::Tool::Choose && tool != marks::Tool::Photo && !isEffect(tool); }

// Whether that means anything for what the tool makes.
bool has(marks::Tool tool, Setting setting) noexcept {
    using enum marks::Tool;
    switch (setting) {
        case Setting::Color: return isColored(tool);
        case Setting::Opacity: return tool != Choose && tool != Blur;
        case Setting::Ground: return tool == Words || tool == Box || tool == Ellipse;
        case Setting::Thickness: return isColored(tool) && !isWritten(tool);
        case Setting::TextSize: return isWritten(tool);
        case Setting::Corner: return tool == Words || tool == Box;
        default: return false;
    }
}

std::int32_t valueOf(const Style& style, Setting setting) noexcept {
    switch (setting) {
        case Setting::Color: return static_cast<std::int32_t>(style.color);
        case Setting::Ground: return style.fill ? static_cast<std::int32_t>(*style.fill) : NoColor;
        case Setting::Opacity: return style.opacity;
        case Setting::Corner: return style.corner;
        default: return style.width;
    }
}

Style with(Style style, Setting setting, std::int32_t value) noexcept {
    switch (setting) {
        case Setting::Color: style.color = static_cast<std::uint32_t>(value); break;
        case Setting::Ground: style.fill = value == NoColor ? std::nullopt : std::optional(static_cast<std::uint32_t>(value)); break;
        case Setting::Opacity: style.opacity = value; break;
        case Setting::Corner: style.corner = value; break;
        default: style.width = value; break;
    }
    return style;
}

}  // namespace

Marks MarkLooks::meant() const {
    if (const Mark* const writing = hand_.writing()) {
        return {*writing};
    }
    return hand_.chosenMarks();
}

std::optional<Tool> MarkLooks::shownTool() const {
    const Marks marks = meant();
    if (marks.empty()) {
        return hand_.tool() == marks::Tool::Choose ? std::nullopt : std::optional(toolOf(hand_.tool()));
    }
    const marks::Tool first = marks::toolOf(marks.front());
    const bool areSame = std::ranges::all_of(marks, [first](const Mark& each) { return marks::toolOf(each) == first; });
    return areSame ? std::optional(toolOf(first)) : std::nullopt;
}

bool MarkLooks::isMine(Setting setting) noexcept {
    switch (setting) {
        case Setting::Color:
        case Setting::Ground:
        case Setting::Thickness:
        case Setting::TextSize:
        case Setting::Opacity:
        case Setting::Corner: return true;
        default: return false;
    }
}

bool MarkLooks::isOn(Setting setting) const {
    const Marks marks = meant();
    return marks.empty() ? has(hand_.tool(), setting) : std::ranges::any_of(marks, [setting](const Mark& each) { return has(marks::toolOf(each), setting); });
}

std::optional<std::int32_t> MarkLooks::value(Setting setting) const {
    Marks marks = meant();
    if (marks.empty()) {
        return valueOf(hand_.style(hand_.tool()), setting);
    }
    std::erase_if(marks, [setting](const Mark& each) { return !has(marks::toolOf(each), setting); });
    if (marks.empty()) {
        return std::nullopt;
    }
    const std::int32_t first = valueOf(marks.front().style, setting);
    const bool areSame = std::ranges::all_of(marks, [&](const Mark& each) { return valueOf(each.style, setting) == first; });
    return areSame ? std::optional(first) : std::nullopt;
}

Limits MarkLooks::limits(Setting setting) noexcept {
    switch (setting) {
        case Setting::Color: return {0, 0xFFFFFF};
        case Setting::Ground: return {NoColor, 0xFFFFFF};
        case Setting::TextSize: return {marks::SmallestFont, marks::LargestFont};
        case Setting::Opacity: return {5, 100};  // with less nobody would find it again
        case Setting::Corner: return {0, 200};
        default: return {1, 100};
    }
}

Marks MarkLooks::set(Setting setting, std::int32_t value) {
    Marks marks = meant();
    std::erase_if(marks, [setting](const Mark& each) { return !has(marks::toolOf(each), setting); });
    std::vector<marks::Tool> tools;
    std::ranges::transform(marks, std::back_inserter(tools), marks::toolOf);
    if (marks.empty()) {
        tools.push_back(hand_.tool());
    }
    for (const marks::Tool tool : tools) {  // the next ones look like that too
        hand_.setStyle(tool, with(hand_.style(tool), setting, value));
    }
    if (hand_.writing()) {
        hand_.restyleWriting(with(hand_.writing()->style, setting, value));
        return {};
    }
    for (Mark& mark : marks) {
        const Style next = with(mark.style, setting, value);
        mark = marks::restyled(std::move(mark), next);
    }
    return marks;
}

}  // namespace snip::editing
