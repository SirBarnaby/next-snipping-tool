#include "editing/Tools.h"

#include <algorithm>
#include <array>
#include <utility>

namespace snip::editing {
namespace {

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
    {Tool::Blur, marks::Tool::Blur},
    {Tool::Dim, marks::Tool::Dim},
    {Tool::Photo, marks::Tool::Photo},
}};

// The same letters as in other programs for pictures, where they have such a tool.
constexpr Keys<Tool> Letters[] = {
    {Tool::Select, {.key = 'V'}}, {Tool::Hand, {.key = 'H'}},        {Tool::Zoom, {.key = 'Z'}},    {Tool::PickColor, {.key = 'I'}},
    {Tool::Crop, {.key = 'C'}},   {Tool::Freeze, {.key = 'F'}},      {Tool::Blur, {.key = 'B'}},    {Tool::Fill, {.key = 'G'}},
    {Tool::Dim, {.key = 'D'}},    {Tool::Eraser, {.key = 'E'}},      {Tool::Words, {.key = 'T'}},   {Tool::Pen, {.key = 'P'}},
    {Tool::Highlighter, {.key = 'M'}}, {Tool::Line, {.key = 'L'}},   {Tool::Arrow, {.key = 'A'}},   {Tool::Box, {.key = 'R'}},
    {Tool::Ellipse, {.key = 'O'}},     {Tool::Step, {.key = 'N'}},   {Tool::Ruler, {.key = 'U'}},
};

}  // namespace

std::optional<marks::Tool> handTool(Tool tool) noexcept {
    const auto same = std::ranges::find(Same, tool, &std::pair<Tool, marks::Tool>::first);
    return same == Same.end() ? std::nullopt : std::optional(same->second);
}

Tool toolOf(marks::Tool tool) noexcept { return std::ranges::find(Same, tool, &std::pair<Tool, marks::Tool>::second)->first; }

ToolNames namesOf(Tool tool) noexcept {
    switch (tool) {
        case Tool::Select: return {Text::SelectTool, Text::SelectTool};
        case Tool::Hand: return {Text::HandTool, Text::HandTool};
        case Tool::Zoom: return {Text::ZoomTool, Text::ZoomTool};
        case Tool::PickColor: return {Text::PickColorTool, Text::PickColorTool};
        case Tool::Crop: return {Text::Crop, Text::Crop};
        case Tool::Freeze: return {Text::Freeze, Text::FreezePart};
        case Tool::Blur: return {Text::BlurTool, Text::BlurPart};
        case Tool::Dim: return {Text::DimTool, Text::DimTool};
        case Tool::Eraser: return {Text::EraserTool, Text::EraserTool};
        case Tool::Ruler: return {Text::RulerTool, Text::RulerTool};
        case Tool::Words: return {Text::TextTool, Text::AddText};
        case Tool::Pen: return {Text::PenTool, Text::PenTool};
        case Tool::Highlighter: return {Text::HighlighterTool, Text::HighlighterTool};
        case Tool::Line: return {Text::LineTool, Text::LineTool};
        case Tool::Arrow: return {Text::ArrowTool, Text::ArrowTool};
        case Tool::Box: return {Text::BoxTool, Text::BoxTool};
        case Tool::Ellipse: return {Text::CircleTool, Text::CircleTool};
        case Tool::Step: return {Text::NumbersTool, Text::NumbersTool};
        case Tool::Photo: return {Text::AddedPicture, Text::AddedPicture};
        case Tool::Fill: break;
    }
    return {Text::FillTool, Text::FillPart};
}

Text helpOf(Tool tool) noexcept {
    switch (tool) {
        case Tool::Select: return Text::SelectHelp;
        case Tool::Hand: return Text::HandHelp;
        case Tool::Zoom: return Text::ZoomHelp;
        case Tool::PickColor: return Text::PickColorHelp;
        case Tool::Freeze: return Text::FreezeHelp;
        case Tool::Blur:
        case Tool::Fill: return Text::HideHelp;
        case Tool::Dim: return Text::DimHelp;
        case Tool::Eraser: return Text::EraserHelp;
        case Tool::Words: return Text::TextHelp;
        case Tool::Pen:
        case Tool::Highlighter:
        case Tool::Ruler: return Text::PenHelp;
        case Tool::Line:
        case Tool::Arrow: return Text::LineHelp;
        case Tool::Box:
        case Tool::Ellipse: return Text::BoxHelp;
        case Tool::Step: return Text::NumbersHelp;
        case Tool::Photo: return Text::ChosenHelp;
        case Tool::Crop: break;
    }
    return Text::CropHelp;
}

std::optional<Tool> toolFor(const KeyPress& press) noexcept { return find(Letters, press); }

std::wstring keyWords(Tool tool) { return wordsFor(Letters, tool); }

}  // namespace snip::editing
