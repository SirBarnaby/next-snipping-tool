#pragma once

#include "editing/Keys.h"
#include "editing/Settings.h"
#include "editing/Tools.h"
#include "marks/MarkHand.h"

#include <cstdint>
#include <optional>
#include <string>

// What there is to do in the window for drawing on a snip.
namespace snip::draw {

using editing::CommandLook;
using editing::KeyPress;
using editing::Limits;
using editing::Setting;
using editing::Tool;

enum class Command : std::uint8_t {
    Undo,
    Redo,
    // For the chosen marks
    Duplicate,
    Delete,
    ToFront,
    ToBack,
    UseLook,  // for the next ones of that kind
    ChooseAll,
    // For all of the picture
    Rotate,
    ApplyCrop,
    CancelCrop,
    // Up to the window
    AddPicture,  // another one, over the snip
    Pin,
    Copy,
    SaveAs,
    Save,
    New,  // another snip, now
    OpenFile,
    OpenWith,
    Print,
    Share,
    Settings,
    EasyMode,
    ProMode,
};

[[nodiscard]] std::optional<Command> commandOf(const KeyPress& press) noexcept;
[[nodiscard]] std::optional<Tool> toolOf(const KeyPress& press) noexcept;
// Such as Ctrl+Z. Empty if there is none.
[[nodiscard]] std::wstring keyWords(Command command);

[[nodiscard]] editing::ToolNames namesOf(Command command) noexcept;
// How the tool is used here, in one line.
[[nodiscard]] Text helpOf(Tool tool) noexcept;
// The command UseLook for what this tool makes.
[[nodiscard]] Text useLookFor(marks::Tool tool) noexcept;

}  // namespace snip::draw
