// Windows far outside every screen, so nobody sees the test. To Windows they are there all the same.

#include "Check.h"
#include "win/ClickThrough.h"
#include "win/Handle.h"
#include "win/PointerOn.h"

#include <dwmapi.h>

using namespace snip;

namespace {

constexpr RECT Place{-28000, -28000, -27800, -27900};
constexpr POINT Middle{-27900, -27950};

// With SS_NOTIFY it is there for the mouse, unlike other windows of this kind.
Owned<HWND, DestroyWindow> makeWindow() {
    Owned<HWND, DestroyWindow> window(CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | SS_NOTIFY,
                                                      Place.left, Place.top, Place.right - Place.left, Place.bottom - Place.top, nullptr, nullptr,
                                                      GetModuleHandleW(nullptr), nullptr));
    SetLayeredWindowAttributes(window.get(), 0, 255, LWA_ALPHA);
    ShowWindow(window.get(), SW_SHOWNOACTIVATE);
    return window;
}

void onlyWhatTheMouseMeans() {
    const auto window = makeWindow();
    const auto isThere = [&] { return isInFrontAt(window.get(), Middle); };
    CHECK(isThere() && !isInFrontAt(window.get(), {Place.right, Middle.y}));
    {
        // A pin or a menu lies over it.
        const auto over = makeWindow();
        CHECK(!isThere() && isInFrontAt(over.get(), Middle));
        const BOOL yes = TRUE;  // as the snip view while nobody snips
        DwmSetWindowAttribute(over.get(), DWMWA_CLOAK, &yes, sizeof yes);
        CHECK(isThere());
    }
    SetLayeredWindowAttributes(window.get(), 0, 1, LWA_ALPHA);  // as the card while its picture sways
    CHECK(isThere());
    SetLayeredWindowAttributes(window.get(), 0, 0, LWA_ALPHA);  // before it comes
    CHECK(!isThere());
    SetLayeredWindowAttributes(window.get(), 0, 255, LWA_ALPHA);
    SetWindowRgn(window.get(), CreateRectRgn(0, 0, 50, 100), FALSE);  // cut off at the edge of its screen
    CHECK(!isThere());
    SetWindowRgn(window.get(), nullptr, FALSE);
    letMouseThrough(window.get(), true);  // as it leaves
    CHECK(!isThere());
    letMouseThrough(window.get(), false);
    CHECK(isThere());
    ShowWindow(window.get(), SW_HIDE);
    CHECK(!isThere());
}

}  // namespace

int main() {
    onlyWhatTheMouseMeans();
    return snip::test::checkResult();
}
