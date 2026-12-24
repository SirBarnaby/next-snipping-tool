#include "win/Alarm.h"

#include "win/HiddenWindow.h"

#include <utility>

namespace snip {

namespace {

constexpr UINT_PTR Timer = 1;

}  // namespace

Alarm::Alarm(std::function<void()> ring)
    : ring_(std::move(ring)), window_(makeHiddenWindow(L"SnippingAlarm", windowProcOf<Alarm, &Alarm::handle>, this, Hears::Messages)) {}

Alarm::~Alarm() {
    DestroyWindow(window_);  // and the timer with it
}

void Alarm::set(std::chrono::milliseconds wait) {
    if (SetTimer(window_, Timer, static_cast<UINT>(wait.count()), nullptr) == 0) {
        throwLastError("SetTimer");
    }
    isSet_ = true;
}

void Alarm::stop() noexcept {
    if (std::exchange(isSet_, false)) {
        KillTimer(window_, Timer);
    }
}

LRESULT Alarm::handle(UINT message, WPARAM wide, LPARAM data) {
    if (message != WM_TIMER) {
        return DefWindowProcW(window_, message, wide, data);
    }
    // One that was stopped a moment ago can still have its message on the way.
    if (isSet_) {
        stop();
        ring_();
    }
    return 0;
}

EventWatch::EventWatch(HANDLE event, std::function<void()> heard) : event_(event), heard_(std::move(heard)) {
    again();
}

EventWatch::~EventWatch() {
    stop();
}

void EventWatch::again() {
    stop();
    const auto tell = [](void* self, BOOLEAN) { static_cast<EventWatch*>(self)->heard_(); };
    if (!RegisterWaitForSingleObject(&wait_, event_, tell, this, INFINITE, WT_EXECUTEONLYONCE)) {
        wait_ = nullptr;
        throwLastError("RegisterWaitForSingleObject");
    }
}

// Afterwards nothing calls `heard_` any more.
void EventWatch::stop() noexcept {
    if (HANDLE const wait = std::exchange(wait_, nullptr)) {
        (void)UnregisterWaitEx(wait, INVALID_HANDLE_VALUE);
    }
}

}  // namespace snip
