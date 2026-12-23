// Windows far outside every screen, so nobody sees the test. To Windows they are there all the same.

#include "Check.h"
#include "OnWindows.h"
#include "win/SeenWatch.h"

#include <dwmapi.h>

using namespace snip;

namespace {

constexpr int Far = -30000;

class TestWindow {
public:
    TestWindow(DWORD style, int left, int width)
        : window_(CreateWindowExW(style | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, Far + left, Far, width, 100,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr)) {}
    ~TestWindow() { DestroyWindow(window_); }
    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;

    [[nodiscard]] HWND get() const { return window_; }
    // In front of all others.
    void show() const { SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW); }
    void hide() const { ShowWindow(window_, SW_HIDE); }

private:
    HWND window_;
};

void onlyWhatCoversAllOfIt() {
    const TestWindow window(0, 0, 200);
    CHECK(!isSeen(window.get()));  // not shown yet
    window.show();
    CHECK(isSeen(window.get()));

    const TestWindow left(0, -10, 150);
    const TestWindow right(0, 100, 150);
    left.show();
    CHECK(isSeen(window.get()));
    right.show();
    CHECK(!isSeen(window.get()));  // each covers a part
    CHECK(isSeen(left.get()));     // the other lies over it only in part
    window.show();                 // back to the front
    CHECK(isSeen(window.get()));

    const TestWindow over(WS_EX_LAYERED, -10, 300);
    over.show();
    CHECK(isSeen(window.get()));  // nothing was drawn into that one yet
    SetLayeredWindowAttributes(over.get(), 0, 255, LWA_ALPHA);
    CHECK(!isSeen(window.get()));
    SetLayeredWindowAttributes(over.get(), 0, 254, LWA_ALPHA);
    CHECK(isSeen(window.get()));
    SetLayeredWindowAttributes(over.get(), 0, 255, LWA_ALPHA);
    SetWindowRgn(over.get(), CreateEllipticRgn(0, 0, 300, 100), FALSE);
    CHECK(isSeen(window.get()));
    SetWindowRgn(over.get(), nullptr, FALSE);
    CHECK(!isSeen(window.get()));
    // Sent away by its program, as those are that Windows keeps ready.
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(over.get(), DWMWA_CLOAK, &yes, sizeof yes);
    CHECK(isSeen(window.get()));
}

void hearsWhenItComesBack() {
    const TestWindow window(0, 0, 200);
    const TestWindow over(0, 0, 200);
    window.show();
    int changes = 0;
    SeenWatch watch(window.get(), [&] { ++changes; });
    watch.look();
    CHECK(watch.isSeen() && changes == 0);
    over.show();
    watch.look();  // too soon to look again
    CHECK(watch.isSeen());
    CHECK(test::waitFor(
        [&] {
            watch.look();
            return !watch.isSeen();
        },
        test::handleMessages));
    CHECK(changes == 1);
    // From here on nobody has to ask it.
    over.hide();
    CHECK(test::waitFor([&] { return watch.isSeen(); }, test::handleMessages) && changes == 2);
}

}  // namespace

int main() {
    onlyWhatCoversAllOfIt();
    hearsWhenItComesBack();
    return test::checkResult();
}
