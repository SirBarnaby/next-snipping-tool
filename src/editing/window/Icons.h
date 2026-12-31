#pragma once

#include "editing/Tools.h"
#include "editing/window/Xaml.h"

#include <string>

namespace snip::editing {

struct Icon {
    wchar_t letter = 0;                // in Windows' own font for icons
    const wchar_t* drawing = nullptr;  // ours, on 16 by 16, where that font has none
};
[[nodiscard]] Icon iconOf(Tool tool) noexcept;

// In the markup, and as a control. They stay as they are when the text gets larger, as on Windows' own bars.
[[nodiscard]] std::wstring markupOf(const Icon& icon, int size = 16);
[[nodiscard]] xaml::Controls::IconElement elementOf(const Icon& icon);

}  // namespace snip::editing
