#pragma once

#include "marks/Mark.h"

#include <winrt/Windows.UI.Input.Inking.h>

namespace snip::marks {

// A line by hand as Windows' own ink has it, in black. Its color and how much shows through it are left to
// whoever draws it.
[[nodiscard]] winrt::Windows::UI::Input::Inking::InkStroke strokeOf(const Ink& ink);

// The other way around: with the color and the pen that it was drawn with. It has no number yet.
[[nodiscard]] Mark markOf(const winrt::Windows::UI::Input::Inking::InkStroke& stroke);

}  // namespace snip::marks
