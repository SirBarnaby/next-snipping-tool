#pragma once

#include <windows.h>

#include <shellscalingapi.h>

namespace snip {

// How large things are on this screen. 96 is 100%.
[[nodiscard]] inline unsigned dpiOf(HMONITOR screen) noexcept {
    UINT dpi = USER_DEFAULT_SCREEN_DPI;
    UINT same = dpi;
    GetDpiForMonitor(screen, MDT_EFFECTIVE_DPI, &dpi, &same);
    return dpi;
}

}  // namespace snip
