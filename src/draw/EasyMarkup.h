#pragma once

#include <string>

namespace snip::draw {

// What the window for drawing on a snip is made of in Easy mode, in the language of Windows' own controls. Every size
// is that of Windows' own app for this.
[[nodiscard]] std::wstring easyMarkup();

}  // namespace snip::draw
