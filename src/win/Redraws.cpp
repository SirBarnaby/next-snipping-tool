#include "win/Redraws.h"

#include "win/HiddenWindow.h"

#include <dwmapi.h>

#include <utility>

namespace snip {

namespace {

constexpr UINT Redrawn = WM_APP;
constexpr UINT_PTR Timer = 1;
// While the screen is off nothing is put together, and whatever is on its way must arrive all the same.
constexpr std::chrono::milliseconds AtLeastEvery{50};

}  // namespace

Redraws::Redraws(std::function<void()> each)
    : each_(std::move(each)), window_(makeHiddenWindow(L"SnippingRedraws", windowProcOf<Redraws, &Redraws::handle>, this, Hears::Messages)) {}

Redraws::~Redraws() {
    stop();
    state_ = State::Over;
    state_.notify_one();
    thread_.reset();  // waits for one redraw at most
    DestroyWindow(window_);
}

void Redraws::start() {
    if (isRunning()) {
        return;
    }
    if (!thread_) {
        thread_.emplace([this] { watch(); });
    }
    last_ = now();
    SetTimer(window_, Timer, static_cast<UINT>(AtLeastEvery.count()), nullptr);
    state_ = State::Running;
    state_.notify_one();
}

void Redraws::stop() noexcept {
    if (isRunning()) {
        state_ = State::Idle;
        KillTimer(window_, Timer);
    }
}

void Redraws::watch() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);  // it only ever waits
    state_.wait(State::Idle);
    while (state_ != State::Over) {
        if (FAILED(DwmFlush())) {
            Sleep(static_cast<DWORD>(AtLeastEvery.count()));
        } else if (!isOnItsWay_.exchange(true)) {
            PostMessageW(window_, Redrawn, 0, 0);
        }
        state_.wait(State::Idle);
    }
}

LRESULT Redraws::handle(UINT message, WPARAM wide, LPARAM data) {
    if (message != Redrawn && message != WM_TIMER) {
        return DefWindowProcW(window_, message, wide, data);
    }
    if (message == Redrawn) {
        isOnItsWay_ = false;
        last_ = now();
    } else if (now() - last_ < AtLeastEvery) {
        return 0;  // or whoever counts the calls would take it for a redraw
    }
    // It may have been stopped while the message was on its way.
    if (isRunning()) {
        each_();
    }
    return 0;
}

}  // namespace snip
