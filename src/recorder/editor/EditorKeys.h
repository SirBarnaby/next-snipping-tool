#pragma once

#include "recorder/editor/EditorTools.h"

#include <optional>
#include <string>

// Which keys do what in the frame editor. The tooltips and the menu say the same.
namespace snip::recorder::editor {

using editing::keyWords;
using editing::tipWords;

[[nodiscard]] std::optional<Command> commandOf(const KeyPress& press) noexcept;
[[nodiscard]] std::optional<Tool> toolOf(const KeyPress& press) noexcept;

// Such as Ctrl+Z. Empty if there is none.
[[nodiscard]] std::wstring keyWords(Command command);

}  // namespace snip::recorder::editor
