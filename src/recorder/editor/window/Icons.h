#pragma once

#include "editing/window/Icons.h"
#include "recorder/editor/EditorTools.h"

namespace snip::recorder::editor {

using editing::elementOf;
using editing::Icon;
using editing::iconOf;
using editing::markupOf;

// Nothing for a command that only stands in the menu.
[[nodiscard]] Icon iconOf(Command command) noexcept;

}  // namespace snip::recorder::editor
