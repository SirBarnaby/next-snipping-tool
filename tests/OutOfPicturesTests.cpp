#include "Check.h"
#include "win/OutOfPictures.h"

#include <stdexcept>

using snip::isOutOfPictures;
using snip::keepOutOfPictures;
using snip::test::throws;

namespace {

// One pixel, far outside every screen, so nobody sees the test.
class TestWindow {
public:
    explicit TestWindow(DWORD style)
        : window_(CreateWindowExW(style | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, -30000,
                                  -30000, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr)) {}
    ~TestWindow() { DestroyWindow(window_); }
    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;

    [[nodiscard]] HWND get() const { return window_; }

private:
    HWND window_;
};

void staysOutWhenHiddenAndShown() {
    const TestWindow window(WS_EX_LAYERED);
    CHECK(window.get() != nullptr);
    SetLayeredWindowAttributes(window.get(), 0, 255, LWA_ALPHA);
    CHECK(!isOutOfPictures(window.get()));
    keepOutOfPictures(window.get());
    for (int i = 0; i < 3; ++i) {
        ShowWindow(window.get(), SW_SHOWNOACTIVATE);
        CHECK(isOutOfPictures(window.get()));
        ShowWindow(window.get(), SW_HIDE);
        CHECK(isOutOfPictures(window.get()));
    }
}

void refusesWindowsThatWouldTurnBlack() {
    const TestWindow window(0);
    CHECK(throws<std::invalid_argument>([&] { keepOutOfPictures(window.get()); }));
}

}  // namespace

int main() {
    staysOutWhenHiddenAndShown();
    refusesWindowsThatWouldTurnBlack();
    return snip::test::checkResult();
}
