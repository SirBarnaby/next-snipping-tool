#include "win/Redraws.h"

#include "win/HiddenWindow.h"

#include <dwmapi.h>

#include <utility>

namespace snip {

namespace {

constexpr UINT Redrawn = WM_APP;
constexpr UINT_PTR Timer = 1;
// While the screen is off nothing is put together, and whatever is on its way must arrive all the same.
constexpr UINT AtLeastEvery = 50;

}  // namespace

Redraws::Redraws(std::function<void()> each)
    : each_(std::move(each)), window_(makeHiddenWindow(L"SnippingRedraws", windowProcOf<Redraws, &Redraws::handle>, this, Hears::Messages)) {}

Redraws::~Redraws() {
    stop();
    thread_.reset();  // waits for one redraw at most
    DestroyWindow(window_);
}

void Redraws::start() {
    if (isRunning_) {
        return;
    }
    if (!thread_) {
        thread_.emplace([this](const std::stop_token& stop) { wait(stop); });
    }
    SetTimer(window_, Timer, AtLeastEvery, nullptr);
    {
        const std::scoped_lock lock(mutex_);
        isRunning_ = true;
    }
    changed_.notify_one();
}

void Redraws::stop() noexcept {
    if (isRunning_.exchange(false)) {
        KillTimer(window_, Timer);
    }
}

void Redraws::wait(const std::stop_token& stop) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);  // it only ever waits
    while (!stop.stop_requested()) {
        {
            std::unique_lock lock(mutex_);
            if (!changed_.wait(lock, stop, [this] { return isRunning_.load(); })) {
                return;
            }
        }
        if (FAILED(DwmFlush())) {
            Sleep(AtLeastEvery);
        } else if (!isOnItsWay_.exchange(true)) {
            PostMessageW(window_, Redrawn, 0, 0);
        }
    }
}

LRESULT Redraws::handle(UINT message, WPARAM wide, LPARAM data) {
    if (message != Redrawn && message != WM_TIMER) {
        return DefWindowProcW(window_, message, wide, data);
    }
    if (message == Redrawn) {
        isOnItsWay_ = false;
    }
    // It may have been stopped while the message was on its way.
    if (isRunning_) {
        each_();
    }
    return 0;
}

}  // namespace snip
