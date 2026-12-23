#pragma once

#include "core/Shortcut.h"

#include <windows.h>

#include <functional>

namespace snip::keys {

// A shortcut that Windows gives to one program only. For those that nobody else has, such as
// Win+Shift+F. Win+Shift+S is taken by Windows itself, so it needs KeyListener.
class HotKey {
public:
    // Belongs to the thread that makes it, which must handle its window messages.
    HotKey(const Shortcut& keys, std::function<void()> pressed);
    ~HotKey();
    HotKey(const HotKey&) = delete;
    HotKey& operator=(const HotKey&) = delete;

    // False if another app uses it.
    [[nodiscard]] bool isOurs() const noexcept { return isOurs_; }
    [[nodiscard]] HWND window() const noexcept { return window_; }

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);

    std::function<void()> pressed_;
    HWND window_ = nullptr;
    bool isOurs_ = false;
};

// Whether Windows would give it to a program right now.
[[nodiscard]] bool isFree(const Shortcut& keys);

}  // namespace snip::keys
