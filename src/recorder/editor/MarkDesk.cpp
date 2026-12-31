#include "recorder/editor/MarkDesk.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

namespace snip::recorder::editor {
namespace {

using marks::Mark;
using marks::Marks;
using marks::Style;

constexpr std::array<std::pair<Tool, marks::Tool>, marks::Tools> Same = {{
    {Tool::Select, marks::Tool::Choose},
    {Tool::Words, marks::Tool::Words},
    {Tool::Pen, marks::Tool::Pen},
    {Tool::Highlighter, marks::Tool::Highlighter},
    {Tool::Line, marks::Tool::Line},
    {Tool::Arrow, marks::Tool::Arrow},
    {Tool::Box, marks::Tool::Box},
    {Tool::Ellipse, marks::Tool::Ellipse},
    {Tool::Step, marks::Tool::Step},
}};

bool isWritten(marks::Tool tool) noexcept { return tool == marks::Tool::Words || tool == marks::Tool::Step; }

// Whether that means anything for what the tool makes.
bool has(marks::Tool tool, Setting setting) noexcept {
    using enum marks::Tool;
    switch (setting) {
        case Setting::Color:
        case Setting::Opacity: return tool != Choose;
        case Setting::Ground: return tool == Words || tool == Box || tool == Ellipse;
        case Setting::Thickness: return tool != Choose && !isWritten(tool);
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

MarkDesk::MarkDesk(MarkPaint paint, Doors doors, marks::MarkId last)
    : paint_(std::move(paint)), doors_(std::move(doors)), last_(last), hand_(handDoors()) {}

marks::MarkHand::Doors MarkDesk::handDoors() {
    return {.picture =
                [this] {
                    const Area& crop = doors_.clip().view.crop;
                    return Rect{static_cast<std::int32_t>(crop.left), static_cast<std::int32_t>(crop.top), static_cast<std::int32_t>(crop.right),
                                static_cast<std::int32_t>(crop.bottom)};
                },
            .marks = [this] { return shown(); },
            .put = [this](const Marks& marks, bool isNudge) { put(marks, isNudge); },
            .remove =
                [this](const std::vector<marks::MarkId>& ids) {
                    doors_.change(std::nullopt, [&](Clip& clip) { std::ranges::for_each(ids, [&](marks::MarkId id) { clip.removeMark(id); }); });
                },
            .newId = [this] { return ++last_; },
            .measured = [this](Mark mark) { return paint_.measured(std::move(mark)); }};
}

std::optional<marks::Tool> MarkDesk::handTool(Tool tool) noexcept {
    const auto same = std::ranges::find(Same, tool, &std::pair<Tool, marks::Tool>::first);
    return same == Same.end() ? std::nullopt : std::optional(same->second);
}

Tool MarkDesk::toolOf(marks::Tool tool) noexcept { return std::ranges::find(Same, tool, &std::pair<Tool, marks::Tool>::second)->first; }

void MarkDesk::use(Tool tool) {
    if (const auto same = handTool(tool)) {
        hand_.use(*same);
        return;
    }
    hand_.use(marks::Tool::Choose);
    // To look around, or for a color of theirs. Everything else is about the pictures.
    if (tool != Tool::Hand && tool != Tool::Zoom && tool != Tool::PickColor) {
        hand_.letGo();
    }
}

Marks MarkDesk::shown() const {
    Marks marks;
    for (const ClipMark& each : doors_.clip().marks) {
        if (Clip::shows(doors_.frame(), each.mark.id)) {
            marks.push_back(each.mark);
        }
    }
    return marks;
}

ClipMark MarkDesk::painted(Mark mark) const {
    auto picture = paint_.picture(mark);
    return {.mark = std::move(mark), .picture = std::move(picture)};
}

void MarkDesk::put(const Marks& marks, bool isNudge) {
    std::vector<ClipMark> ready;
    std::ranges::transform(marks, std::back_inserter(ready), [this](const Mark& mark) { return painted(mark); });
    const std::vector<FrameRange> frames = doors_.meant();
    doors_.change(isNudge ? std::optional(Setting::MarkPlace) : std::nullopt, [&](Clip& clip) {
        for (ClipMark& mark : ready) {
            const bool isThere = std::ranges::any_of(clip.marks, [&](const ClipMark& each) { return each.mark.id == mark.mark.id; });
            isThere ? clip.changeMark(std::move(mark)) : clip.addMark(std::move(mark), frames);
        }
    });
}

// ---- Settings ----

Marks MarkDesk::meant() const {
    if (const Mark* const writing = hand_.writing()) {
        return {*writing};
    }
    return hand_.chosenMarks();
}

std::optional<Tool> MarkDesk::shownTool() const {
    const Marks marks = meant();
    if (marks.empty()) {
        return hand_.tool() == marks::Tool::Choose ? std::nullopt : std::optional(toolOf(hand_.tool()));
    }
    const marks::Tool first = marks::toolOf(marks.front());
    const bool areSame = std::ranges::all_of(marks, [first](const Mark& each) { return marks::toolOf(each) == first; });
    return areSame ? std::optional(toolOf(first)) : std::nullopt;
}

bool MarkDesk::isMine(Setting setting) noexcept {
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

bool MarkDesk::isOn(Setting setting) const {
    const Marks marks = meant();
    return marks.empty() ? has(hand_.tool(), setting) : std::ranges::any_of(marks, [setting](const Mark& each) { return has(marks::toolOf(each), setting); });
}

std::optional<std::int32_t> MarkDesk::value(Setting setting) const {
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

Limits MarkDesk::limits(Setting setting) noexcept {
    switch (setting) {
        case Setting::Color: return {0, 0xFFFFFF};
        case Setting::Ground: return {NoColor, 0xFFFFFF};
        case Setting::TextSize: return {marks::SmallestFont, marks::LargestFont};
        case Setting::Opacity: return {5, 100};  // with less nobody would find it again
        case Setting::Corner: return {0, 200};
        default: return {1, 100};
    }
}

void MarkDesk::set(Setting setting, std::int32_t value) {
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
        return;
    }
    if (marks.empty()) {
        return;
    }
    std::vector<ClipMark> ready;
    std::ranges::transform(marks, std::back_inserter(ready), [&](const Mark& mark) {
        return painted(paint_.measured(marks::restyled(mark, with(mark.style, setting, value))));
    });
    doors_.change(setting, [&](Clip& clip) { std::ranges::for_each(ready, [&](ClipMark& mark) { clip.changeMark(std::move(mark)); }); });
}

// ---- Commands ----

bool MarkDesk::isMine(Command command) noexcept {
    switch (command) {
        case Command::CutMarks:
        case Command::CopyMarks:
        case Command::PasteMarks:
        case Command::DuplicateMarks:
        case Command::DeleteMarks:
        case Command::ToFront:
        case Command::ToBack:
        case Command::ShowInAll:
        case Command::ShowInChosen: return true;
        default: return false;
    }
}

bool MarkDesk::isOn(Command command) const {
    switch (command) {
        case Command::PasteMarks: return !copied_.empty() && canPaint();
        case Command::ShowInAll:
        case Command::ShowInChosen: return hasChosen() && doors_.clip().frames.size() > 1;
        default: return hasChosen();
    }
}

bool MarkDesk::isChecked(Command command) const {
    const std::vector<marks::MarkId> chosen = hand_.chosen();
    const auto areOn = [&](const std::vector<FrameRange>& frames) {
        return !chosen.empty() && std::ranges::all_of(chosen, [&](marks::MarkId id) { return doors_.clip().framesWith(id) == frames; });
    };
    switch (command) {
        case Command::ShowInAll: return areOn({{.first = 0, .count = doors_.clip().frames.size()}});
        case Command::ShowInChosen: return areOn(doors_.chosen()) && !isChecked(Command::ShowInAll);
        default: return false;
    }
}

void MarkDesk::run(Command command) {
    if (!isOn(command)) {
        return;
    }
    const auto showOn = [this](const std::vector<FrameRange>& frames) {
        doors_.change(std::nullopt, [this, &frames, ids = hand_.chosen()](Clip& clip) {
            std::ranges::for_each(ids, [&](marks::MarkId id) { clip.showMark(id, frames); });
        });
    };
    switch (command) {
        case Command::CutMarks:
            copied_ = hand_.chosenMarks();
            hand_.removeChosen();
            break;
        case Command::CopyMarks: copied_ = hand_.chosenMarks(); break;
        case Command::PasteMarks: hand_.add(copied_); break;
        case Command::DuplicateMarks: hand_.add(hand_.chosenMarks()); break;
        case Command::DeleteMarks: hand_.removeChosen(); break;
        case Command::ToFront: reorder(true); break;
        case Command::ToBack: reorder(false); break;
        case Command::ShowInAll: showOn({{.first = 0, .count = doors_.clip().frames.size()}}); break;
        case Command::ShowInChosen: showOn(doors_.chosen()); break;
        default: break;
    }
}

// Among each other they stay as they are.
void MarkDesk::reorder(bool toFront) {
    std::vector<marks::MarkId> ids = hand_.chosen();
    if (!toFront) {
        std::ranges::reverse(ids);
    }
    doors_.change(std::nullopt, [&](Clip& clip) {
        for (const marks::MarkId id : ids) {
            toFront ? clip.bringToFront(id) : clip.sendToBack(id);
        }
    });
}

}  // namespace snip::recorder::editor
