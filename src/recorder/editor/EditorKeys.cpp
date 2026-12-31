#include "recorder/editor/EditorKeys.h"

#include "text/Text.h"

#include <algorithm>
#include <iterator>
#include <string_view>

namespace snip::recorder::editor {
namespace {

// Those that are no letters. The numbers are Windows' own.
enum Key { Backspace = 0x08, Enter = 0x0D, Escape = 0x1B, Space = 0x20, End = 0x23, Home = 0x24, Left = 0x25, Right = 0x27, Delete = 0x2E };

template <typename What>
struct Keys {
    What what;
    KeyPress press;
};

// The first one of a command is the one that is told, and of a key the one that it means. For marks see
// EditorModel::meant().
constexpr Keys<Command> Commands[] = {
    {Command::Undo, {.key = 'Z', .ctrl = true}},
    {Command::Redo, {.key = 'Y', .ctrl = true}},
    {Command::Redo, {.key = 'Z', .ctrl = true, .shift = true}},
    {Command::Cut, {.key = 'X', .ctrl = true}},
    {Command::Copy, {.key = 'C', .ctrl = true}},
    {Command::Paste, {.key = 'V', .ctrl = true}},
    {Command::Duplicate, {.key = 'D', .ctrl = true}},
    {Command::Delete, {.key = Key::Delete}},
    {Command::DeleteBefore, {.key = Key::Backspace, .ctrl = true}},
    {Command::DeleteAfter, {.key = Key::Delete, .ctrl = true}},
    {Command::SelectAll, {.key = 'A', .ctrl = true}},
    {Command::ApplyCrop, {.key = Key::Enter}},
    {Command::CancelCrop, {.key = Key::Escape}},
    {Command::CutMarks, {.key = 'X', .ctrl = true}},
    {Command::CopyMarks, {.key = 'C', .ctrl = true}},
    {Command::PasteMarks, {.key = 'V', .ctrl = true}},
    {Command::DuplicateMarks, {.key = 'D', .ctrl = true}},
    {Command::DeleteMarks, {.key = Key::Delete}},
    {Command::FirstFrame, {.key = Key::Home}},
    {Command::PreviousFrame, {.key = Key::Left}},
    {Command::Play, {.key = Key::Space}},
    {Command::NextFrame, {.key = Key::Right}},
    {Command::LastFrame, {.key = Key::End}},
    {Command::CopyGif, {.key = 'C', .ctrl = true, .shift = true}},
    {Command::SaveAs, {.key = 'S', .ctrl = true, .shift = true}},
    {Command::Save, {.key = 'S', .ctrl = true}},
};

// The same letters as in other programs for pictures, where they have such a tool.
constexpr Keys<Tool> Tools[] = {
    {Tool::Select, {.key = 'V'}}, {Tool::Hand, {.key = 'H'}},   {Tool::Zoom, {.key = 'Z'}}, {Tool::PickColor, {.key = 'I'}},
    {Tool::Crop, {.key = 'C'}},   {Tool::Freeze, {.key = 'F'}}, {Tool::Blur, {.key = 'B'}}, {Tool::Fill, {.key = 'G'}},
    {Tool::Words, {.key = 'T'}},  {Tool::Pen, {.key = 'P'}},    {Tool::Highlighter, {.key = 'M'}}, {Tool::Line, {.key = 'L'}},
    {Tool::Arrow, {.key = 'A'}},  {Tool::Box, {.key = 'R'}},    {Tool::Ellipse, {.key = 'O'}},     {Tool::Step, {.key = 'N'}},
};

template <typename What, std::size_t Count>
std::optional<What> find(const Keys<What> (&all)[Count], const KeyPress& press) noexcept {
    const auto found = std::ranges::find(all, press, &Keys<What>::press);
    return found == std::end(all) ? std::nullopt : std::optional(found->what);
}

std::wstring nameOf(int key) {
    switch (key) {
        case Key::Backspace: return std::wstring(text(Text::BackspaceKey));
        case Key::Enter: return std::wstring(text(Text::EnterKey));
        case Key::Escape: return std::wstring(text(Text::EscKey));
        case Key::Space: return std::wstring(text(Text::SpaceKey));
        case Key::End: return std::wstring(text(Text::EndKey));
        case Key::Home: return std::wstring(text(Text::HomeKey));
        case Key::Left: return std::wstring(text(Text::LeftKey));
        case Key::Right: return std::wstring(text(Text::RightKey));
        case Key::Delete: return std::wstring(text(Text::DeleteKey));
        default: return {static_cast<wchar_t>(key)};
    }
}

template <typename What, std::size_t Count>
std::wstring wordsFor(const Keys<What> (&all)[Count], What what) {
    const auto found = std::ranges::find(all, what, &Keys<What>::what);
    if (found == std::end(all)) {
        return {};
    }
    const auto& [key, ctrl, shift] = found->press;
    const std::wstring plain = shift ? text(Text::ShiftKey, {nameOf(key)}) : nameOf(key);
    return ctrl ? text(Text::CtrlKey, {plain}) : plain;
}

}  // namespace

std::optional<Command> commandOf(const KeyPress& press) noexcept { return find(Commands, press); }

std::optional<Tool> toolOf(const KeyPress& press) noexcept { return find(Tools, press); }

std::wstring keyWords(Command command) { return wordsFor(Commands, command); }

std::wstring keyWords(Tool tool) { return wordsFor(Tools, tool); }

std::wstring tipWords(const std::wstring& name, const std::wstring& keys) {
    return keys.empty() ? name : text(Text::TooltipWithShortcut, {name, keys});
}

}  // namespace snip::recorder::editor
