#pragma once

#include "app/Program.h"
#include "core/Image.h"
#include "core/StartOrder.h"

#include <windows.h>

#include <string>

namespace snip::app {

// The class of the window by which setup finds this process and ends it.
inline constexpr wchar_t GivingClass[] = L"SnippingGiving";

// Hands a finished picture to other programs through Windows' own windows: the one for sharing, "Print Pictures", and the
// one for choosing a program. It is a process of its own until that is over, because all of them need the process that
// opened them for as long as they are there, and the app or a window for drawing may be closed meanwhile.
//
// This is that process. Returns what the process ends with, after it has told the person if it didn't work. OLE must be initialized.
[[nodiscard]] int give(const StartOrder::Give& what);

// Starts it for a picture that shows in `window`, which the person has just used. The other program gets a copy of its
// own, which lies in our folder for a day. `stem` is what it is called there. If anything goes wrong, that process says so.
// COM must be initialized.
void givePicture(const Setup& setup, StartOrder::Give::To to, HWND window, const Image& picture, const std::wstring& stem);

}  // namespace snip::app
