#pragma once

#include "recorder/editor/EditorTools.h"
#include "recorder/editor/window/Xaml.h"

#include <string>

namespace snip::recorder::editor {

struct Icon {
    wchar_t letter = 0;                // in Windows' own font for icons
    const wchar_t* drawing = nullptr;  // ours, on 16 by 16, where that font has none
};
// Nothing for a command that only stands in the menu.
[[nodiscard]] Icon iconOf(Command command) noexcept;
[[nodiscard]] Icon iconOf(Tool tool) noexcept;

// In the markup, and as a control. They stay as they are when the text gets larger, as on Windows' own bars.
[[nodiscard]] std::wstring markupOf(const Icon& icon, int size = 16);
[[nodiscard]] xaml::Controls::IconElement elementOf(const Icon& icon);

}  // namespace snip::recorder::editor
