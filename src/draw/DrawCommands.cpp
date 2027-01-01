#include "draw/DrawCommands.h"

#include "core/Keys.h"

namespace snip::draw {
namespace {

// As in the GIF editor. Bringing something to the front has none there either.
constexpr editing::Keys<Command> Commands[] = {
    {Command::Undo, {.key = 'Z', .ctrl = true}},
    {Command::Redo, {.key = 'Y', .ctrl = true}},
    {Command::Redo, {.key = 'Z', .ctrl = true, .shift = true}},
    {Command::Duplicate, {.key = 'D', .ctrl = true}},
    {Command::Delete, {.key = key::Delete}},
    {Command::ChooseAll, {.key = 'A', .ctrl = true}},
    {Command::Rotate, {.key = 'R', .ctrl = true}},
    {Command::ApplyCrop, {.key = key::Enter}},
    {Command::CancelCrop, {.key = key::Escape}},
    {Command::Copy, {.key = 'C', .ctrl = true}},
    {Command::Copy, {.key = key::Insert, .ctrl = true}},
    {Command::SaveAs, {.key = 'S', .ctrl = true, .shift = true}},
    {Command::Save, {.key = 'S', .ctrl = true}},
    {Command::New, {.key = 'N', .ctrl = true}},
    {Command::OpenFile, {.key = 'O', .ctrl = true}},
    {Command::Print, {.key = 'P', .ctrl = true}},
};

}  // namespace

std::optional<Command> commandOf(const KeyPress& press) noexcept { return editing::find(Commands, press); }

std::optional<Tool> toolOf(const KeyPress& press) noexcept {
    const std::optional<Tool> tool = editing::toolFor(press);
    return tool == Tool::Freeze || tool == Tool::Fill ? std::nullopt : tool;  // there are none here
}

std::wstring keyWords(Command command) { return editing::wordsFor(Commands, command); }

editing::ToolNames namesOf(Command command) noexcept {
    switch (command) {
        case Command::Undo: return {Text::Undo, Text::Undo};
        case Command::Redo: return {Text::Redo, Text::Redo};
        case Command::Duplicate: return {Text::Duplicate, Text::Duplicate};
        case Command::Delete: return {Text::Delete, Text::Delete};
        case Command::ToFront: return {Text::BringToFront, Text::BringToFront};
        case Command::ToBack: return {Text::SendToBack, Text::SendToBack};
        case Command::UseLook: return {Text::UseLookForBoxes, Text::UseLookForBoxes};
        case Command::ChooseAll: return {Text::SelectAll, Text::SelectAll};
        case Command::Rotate: return {Text::Rotate, Text::Rotate};
        case Command::ApplyCrop: return {Text::Crop, Text::CropToThis};
        case Command::CancelCrop: return {Text::Cancel, Text::Cancel};
        case Command::AddPicture: return {Text::AddPicture, Text::AddPicture};
        case Command::Pin: return {Text::Pin, Text::Pin};
        case Command::Copy: return {Text::Copy, Text::Copy};
        case Command::SaveAs: return {Text::SaveAs, Text::SaveAs};
        case Command::New: return {Text::NewSnip, Text::NewSnip};
        case Command::OpenFile: return {Text::OpenFile, Text::OpenFile};
        case Command::OpenWith: return {Text::OpenWith, Text::OpenWith};
        case Command::Print: return {Text::Print, Text::Print};
        case Command::Share: return {Text::Share, Text::Share};
        case Command::Settings: return {Text::Settings, Text::Settings};
        case Command::EasyMode: return {Text::EasyMode, Text::EasyMode};
        case Command::ProMode: return {Text::ProMode, Text::ProMode};
        case Command::Save: break;
    }
    return {Text::Save, Text::Save};
}

Text helpOf(Tool tool) noexcept {
    switch (tool) {
        case Tool::Select: return Text::SelectMarkHelp;
        case Tool::PickColor: return Text::PickMarkColorHelp;
        default: return editing::helpOf(tool);
    }
}

Text useLookFor(marks::Tool tool) noexcept {
    switch (tool) {
        case marks::Tool::Words: return Text::UseLookForText;
        case marks::Tool::Pen: return Text::UseLookForPen;
        case marks::Tool::Highlighter: return Text::UseLookForHighlighter;
        case marks::Tool::Line: return Text::UseLookForLines;
        case marks::Tool::Arrow: return Text::UseLookForArrows;
        case marks::Tool::Ellipse: return Text::UseLookForCircles;
        case marks::Tool::Step: return Text::UseLookForNumbers;
        default: return Text::UseLookForBoxes;
    }
}

}  // namespace snip::draw
