#include "Check.h"
#include "win/OutOfPictures.h"

#include <future>
#include <stdexcept>
#include <system_error>
#include <thread>

using snip::isOutOfPictures;
using snip::keepOutOfPictures;
using snip::markOutOfPictures;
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

// Windows refuses a window inside another one, so that stands in for any refusal here. Its thread
// takes it out of there `after` that long, or never.
class RefusedWindow {
public:
    explicit RefusedWindow(DWORD afterMs) : thread_([this, afterMs] { run(afterMs); }) { window_ = made_.get_future().get(); }
    ~RefusedWindow() {
        SetEvent(end_);
        thread_.join();
        CloseHandle(end_);
    }
    RefusedWindow(const RefusedWindow&) = delete;
    RefusedWindow& operator=(const RefusedWindow&) = delete;

    [[nodiscard]] HWND get() const { return window_; }

private:
    void run(DWORD afterMs) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);  // on time on a busy PC too
        const TestWindow outer(0);
        const HWND inner = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 1, 1, outer.get(), nullptr,
                                           GetModuleHandleW(nullptr), nullptr);
        made_.set_value(inner);
        if (WaitForSingleObject(end_, afterMs) == WAIT_TIMEOUT) {
            SetParent(inner, nullptr);
            WaitForSingleObject(end_, INFINITE);
        }
        DestroyWindow(inner);
    }

    HANDLE end_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::promise<HWND> made_;
    HWND window_ = nullptr;
    std::thread thread_;
};

void triesAgainWhenWindowsRefuses() {
    const RefusedWindow window(50);
    CHECK(!SetWindowDisplayAffinity(window.get(), WDA_EXCLUDEFROMCAPTURE));
    markOutOfPictures(window.get());
    CHECK(isOutOfPictures(window.get()));
}

void saysWhenItStaysRefused() {
    const RefusedWindow window(INFINITE);
    CHECK(throws<std::system_error>([&] { markOutOfPictures(window.get()); }));
    CHECK(!isOutOfPictures(window.get()));
    CHECK(throws<std::system_error>([] { markOutOfPictures(nullptr); }));
}

}  // namespace

int main() {
    staysOutWhenHiddenAndShown();
    refusesWindowsThatWouldTurnBlack();
    triesAgainWhenWindowsRefuses();
    saysWhenItStaysRefused();
    return snip::test::checkResult();
}
