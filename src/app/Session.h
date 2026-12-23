#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <functional>
#include <string>

namespace snip::app {

// Tells when the person goes and comes back, and when the program has to end.
class Session {
public:
    struct Events {
        // The PC is locked or asleep, or someone else uses it. False once they are back.
        std::function<void(bool away)> away;
        // Windows shuts down. It may be over as soon as this returns.
        std::function<void()> ending;
        // Setup wants to replace or to remove the program, and waits for it to end in order. If this
        // is left out, it is the same as `ending`.
        std::function<void()> closing;
        std::function<void(bool isOff)> screenOff;  // to save power, or by its own button
    };

    // Belongs to the thread that makes it, which must handle its window messages.
    explicit Session(Events events, const std::wstring& apart = {});
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    [[nodiscard]] HWND window() const noexcept { return window_; }

    // Asks a running program to end, as setup does. False if there is none.
    static bool end(const std::wstring& apart = {}) noexcept;

private:
    enum Reason : unsigned { Locked = 1, Elsewhere = 2, Asleep = 4 };

    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);
    void set(Reason reason, bool on);

    Events events_;
    HWND window_ = nullptr;
    Owned<HPOWERNOTIFY, UnregisterPowerSettingNotification> screen_;
    unsigned reasons_ = 0;
};

[[nodiscard]] bool isLocked() noexcept;

}  // namespace snip::app
