// Reads which windows are open and changes nothing. Its own window is shown cloaked, so that it
// never reaches the screen.

#include "Check.h"
#include "win/SnipWindows.h"

#include <dwmapi.h>

#include <cstdio>

using namespace snip;

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND own = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 77, 88, 333, 222, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    const BOOL yes = TRUE;
    CHECK(SUCCEEDED(DwmSetWindowAttribute(own, DWMWA_CLOAK, &yes, sizeof yes)));
    ShowWindow(own, SW_SHOWNOACTIVATE);
    int asked = 0;
    bool askedForOwn = false;
    const auto windows = findSnipWindows([&](HWND window) {
        ++asked;
        askedForOwn = askedForOwn || window == own;
        return false;
    });
    CHECK(!askedForOwn);  // nobody sees it, so nobody can mean it
    CHECK(static_cast<int>(windows.size()) <= asked);
    for (const SnipWindow& window : windows) {
        CHECK(!window.area.empty());
    }
    CHECK(findSnipWindows([](HWND) { return true; }).empty());
    std::printf("windows that could be snipped now: %zu\n", windows.size());
    DestroyWindow(own);
    return test::checkResult();
}
