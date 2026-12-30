#pragma once

#include "recorder/editor/EditorTools.h"

#include <optional>
#include <string>

// Which keys do what in the frame editor. The tooltips and the menu say the same.
namespace snip::recorder::editor {

struct KeyPress {
    int key = 0;  // as Windows counts them
    bool ctrl = false;
    bool shift = false;

    friend bool operator==(const KeyPress&, const KeyPress&) = default;
};

[[nodiscard]] std::optional<Command> commandOf(const KeyPress& press) noexcept;
[[nodiscard]] std::optional<Tool> toolOf(const KeyPress& press) noexcept;

// Such as Ctrl+Z. Empty if there is none.
[[nodiscard]] std::wstring keyWords(Command command);
[[nodiscard]] std::wstring keyWords(Tool tool);
// What it is, and its keys if it has any.
[[nodiscard]] std::wstring tipWords(const std::wstring& name, const std::wstring& keys);

}  // namespace snip::recorder::editor
