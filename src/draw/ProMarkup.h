#pragma once

#include "draw/DrawCommands.h"
#include "editing/window/CommandButtons.h"
#include "editing/window/Icons.h"
#include "editing/window/Markup.h"

#include <span>
#include <string>

// What the window for drawing on a snip is made of in Pro mode. Most of it is in the GIF editor too.
namespace snip::draw {

// Nothing for a command that has none.
[[nodiscard]] editing::Icon iconOf(Command command) noexcept;

[[nodiscard]] std::span<const editing::CommandPart<Command>> commandParts() noexcept;
[[nodiscard]] std::span<const editing::ToolPart> toolParts() noexcept;
[[nodiscard]] std::span<const editing::SettingPart> settingParts() noexcept;

[[nodiscard]] std::wstring proMarkup();

}  // namespace snip::draw
