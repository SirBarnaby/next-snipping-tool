#include "recorder/editor/EditorKeys.h"

#include "core/Keys.h"

namespace snip::recorder::editor {
namespace {

using editing::Backspace;
using editing::Keys;

// For marks see EditorModel::meant().
constexpr Keys<Command> Commands[] = {
    {Command::Undo, {.key = 'Z', .ctrl = true}},
    {Command::Redo, {.key = 'Y', .ctrl = true}},
    {Command::Redo, {.key = 'Z', .ctrl = true, .shift = true}},
    {Command::Cut, {.key = 'X', .ctrl = true}},
    {Command::Copy, {.key = 'C', .ctrl = true}},
    {Command::Paste, {.key = 'V', .ctrl = true}},
    {Command::Duplicate, {.key = 'D', .ctrl = true}},
    {Command::Delete, {.key = key::Delete}},
    {Command::DeleteBefore, {.key = Backspace, .ctrl = true}},
    {Command::DeleteAfter, {.key = key::Delete, .ctrl = true}},
    {Command::SelectAll, {.key = 'A', .ctrl = true}},
    {Command::ApplyCrop, {.key = key::Enter}},
    {Command::CancelCrop, {.key = key::Escape}},
    {Command::CutMarks, {.key = 'X', .ctrl = true}},
    {Command::CopyMarks, {.key = 'C', .ctrl = true}},
    {Command::PasteMarks, {.key = 'V', .ctrl = true}},
    {Command::DuplicateMarks, {.key = 'D', .ctrl = true}},
    {Command::DeleteMarks, {.key = key::Delete}},
    {Command::FirstFrame, {.key = key::Home}},
    {Command::PreviousFrame, {.key = key::Left}},
    {Command::Play, {.key = key::Space}},
    {Command::NextFrame, {.key = key::Right}},
    {Command::LastFrame, {.key = key::End}},
    {Command::CopyGif, {.key = 'C', .ctrl = true, .shift = true}},
    {Command::SaveAs, {.key = 'S', .ctrl = true, .shift = true}},
    {Command::Save, {.key = 'S', .ctrl = true}},
};

}  // namespace

std::optional<Command> commandOf(const KeyPress& press) noexcept { return editing::find(Commands, press); }

std::optional<Tool> toolOf(const KeyPress& press) noexcept {
    const std::optional<Tool> tool = editing::toolFor(press);
    return tool == Tool::Dim || tool == Tool::Eraser || tool == Tool::Ruler ? std::nullopt : tool;  // there are none here
}

std::wstring keyWords(Command command) { return editing::wordsFor(Commands, command); }

}  // namespace snip::recorder::editor
