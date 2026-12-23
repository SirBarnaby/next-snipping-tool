#pragma once

#include "link/Message.h"

#include <windows.h>

#include <functional>
#include <string>

namespace snip::link {

enum class Role { App, Settings, Editor };

// One end of the talk between our processes. It belongs to the thread that makes it, which must
// handle its window messages.
//
// Windows carries the messages (WM_COPYDATA). It lets no program through that has fewer rights
// than we have, such as a web page's.
class Link {
public:
    // Called while the sender waits, so it may only note what to do. Say yes if you will do it.
    // An answer goes to `from` later.
    using Heard = std::function<bool(const Message& message, HWND from)>;

    // `apart` keeps tests away from an app that is running.
    Link(Role role, Heard heard, const std::wstring& apart = {});
    ~Link();
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;

    // Whether the other side has taken it. False if it is gone, hangs or says no.
    [[nodiscard]] bool send(HWND to, const Message& message) const { return send(to, message, window_); }
    // The same without an end of our own, for when there is nothing to answer.
    [[nodiscard]] static bool tell(HWND to, const Message& message) { return send(to, message, nullptr); }

    // Lets the other side bring its window to the front, right after a click on ours. Without it
    // Windows only makes the taskbar blink.
    static void letComeForward(HWND to) noexcept;

    // Null if there is none.
    [[nodiscard]] static HWND find(Role role, const std::wstring& apart = {}) noexcept;

private:
    [[nodiscard]] static bool send(HWND to, const Message& message, HWND from);
    static LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept;

    Heard heard_;
    HWND window_ = nullptr;
};

}  // namespace snip::link
