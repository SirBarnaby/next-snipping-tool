#pragma once

#include <windows.h>

#include <chrono>
#include <functional>

namespace snip {

// Calls back after a while, once. That comes as a window message, so it also comes while a menu or a
// window of Windows' own has taken over the thread. Our own loop stands still then, and everything that
// it does by the clock with it.
class Alarm {
public:
    // Belongs to the thread that makes it, which must handle its window messages.
    explicit Alarm(std::function<void()> ring);
    ~Alarm();
    Alarm(const Alarm&) = delete;
    Alarm& operator=(const Alarm&) = delete;

    void set(std::chrono::milliseconds wait);  // from now on. What was set before doesn't count any more
    void stop() noexcept;
    [[nodiscard]] bool isSet() const noexcept { return isSet_; }

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);

    std::function<void()> ring_;
    HWND window_ = nullptr;
    bool isSet_ = false;
};

// Tells once when an event of Windows' is set, whatever the thread that made this is doing.
class EventWatch {
public:
    // `heard` is called on another thread and may only pass it on.
    EventWatch(HANDLE event, std::function<void()> heard);
    ~EventWatch();
    EventWatch(const EventWatch&) = delete;
    EventWatch& operator=(const EventWatch&) = delete;

    void again();  // for the next time, after the event was reset

private:
    void stop() noexcept;

    HANDLE event_;
    std::function<void()> heard_;
    HANDLE wait_ = nullptr;
};

}  // namespace snip
