#pragma once

#include <windows.h>

#include <dwmapi.h>

namespace snip {

// Windows cloaks what stays on a virtual desktop while another one shows.
[[nodiscard]] inline bool isOnAnotherDesktop(HWND window) noexcept {
    DWORD cloak = 0;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof cloak);
    return (cloak & DWM_CLOAKED_SHELL) != 0;
}

}  // namespace snip
