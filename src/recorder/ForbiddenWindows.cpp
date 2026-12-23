#include "recorder/ForbiddenWindows.h"

#include <windows.h>
#include <dwmapi.h>

#include <memory>

namespace snip::recorder {
namespace {

struct RegionDeleter {
    using pointer = HRGN;
    void operator()(HRGN region) const noexcept { DeleteObject(region); }
};
using Region = std::unique_ptr<HRGN, RegionDeleter>;

// From the front to the back: what is still uncovered of the area.
struct Search {
    Region uncovered;
    bool found = false;
};

bool canBeSeen(HWND window) {
    DWORD cloaked = 0;  // hidden without being invisible, as on another virtual desktop
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    return IsWindowVisible(window) && !IsIconic(window) && cloaked == 0;
}

BOOL CALLBACK look(HWND window, LPARAM parameter) noexcept {
    auto& search = *reinterpret_cast<Search*>(parameter);
    RECT place{};
    // Without the invisible border that Windows gives to windows.
    if (!canBeSeen(window) ||
        FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &place, sizeof place)) ||
        !RectInRegion(search.uncovered.get(), &place)) {
        return TRUE;
    }
    DWORD affinity = WDA_NONE;
    // Those with WDA_EXCLUDEFROMCAPTURE are missing from the picture, but not black.
    if (GetWindowDisplayAffinity(window, &affinity) && affinity == WDA_MONITOR) {
        search.found = true;
        return FALSE;
    }
    // Layered windows can be seen through, so what is behind them counts too.
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) == 0) {
        const Region covered(CreateRectRgnIndirect(&place));
        CombineRgn(search.uncovered.get(), search.uncovered.get(), covered.get(), RGN_DIFF);
    }
    return TRUE;
}

}  // namespace

bool hasForbiddenWindow(const Rect& area) {
    Search search{.uncovered = Region(CreateRectRgn(area.left, area.top, area.right, area.bottom))};
    EnumWindows(look, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

}  // namespace snip::recorder
