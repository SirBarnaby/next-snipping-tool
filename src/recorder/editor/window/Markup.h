#pragma once

#include "editing/window/Markup.h"
#include "recorder/editor/EditorTools.h"

#include <span>
#include <string>

// What the editor's window is made of. Most of it is in the window for drawing on a snip too.
namespace snip::recorder::editor {

// Those that have a button, a switch or a box, by the name that it has in the markup.
struct CommandPart {
    Command command{};
    const wchar_t* name = nullptr;
};
using editing::SettingKind;
using editing::SettingPart;
using editing::ToolPart;
[[nodiscard]] std::span<const CommandPart> commandParts() noexcept;
[[nodiscard]] std::span<const ToolPart> toolParts() noexcept;

[[nodiscard]] std::span<const SettingPart> settingParts() noexcept;


[[nodiscard]] std::wstring windowMarkup();

}  // namespace snip::recorder::editor
