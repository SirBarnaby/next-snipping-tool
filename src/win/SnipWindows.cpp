#include "win/SnipWindows.h"

#include <dwmapi.h>

#include <cwchar>

namespace snip {

namespace {

struct Search {
    const std::function<bool(HWND)>& isOurs;
    std::vector<SnipWindow> found;
};

bool isSnippable(HWND window) {
    if (!IsWindowVisible(window) || IsIconic(window)) {
        return false;
    }
    // Windows of other desktops and of programs that are asleep are there, but nobody sees them.
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked != 0) {
        return false;
    }
    // Clicks go through such a window, so it only lies over what is meant.
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0) {
        return false;
    }
    // The desktop itself is what is left behind all windows.
    wchar_t name[64]{};
    GetClassNameW(window, name, 64);
    return std::wcscmp(name, L"Progman") != 0 && std::wcscmp(name, L"WorkerW") != 0;
}

}  // namespace

std::vector<SnipWindow> findSnipWindows(const std::function<bool(HWND)>& isOurs) {
    Search search{.isOurs = isOurs, .found = {}};
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto& search = *reinterpret_cast<Search*>(data);
            if (isSnippable(window) && !search.isOurs(window)) {
                RECT area{};
                if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &area, sizeof area))) {
                    GetWindowRect(window, &area);
                }
                const Rect seen{area.left, area.top, area.right, area.bottom};
                if (!seen.empty()) {
                    search.found.push_back({.area = seen});
                }
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return std::move(search.found);
}

}  // namespace snip
