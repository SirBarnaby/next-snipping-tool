#pragma once

#include <windows.h>

#include <functional>

namespace snip::keys {

// A shortcut that Windows gives to one program only. For those that nobody else has, such as
// Win+Shift+F. Win+Shift+S is taken by Windows itself, so it needs KeyListener.
class HotKey {
public:
    // Belongs to the thread that makes it, which must handle its window messages. `modifiers` are
    // MOD_WIN and so on.
    HotKey(UINT modifiers, UINT key, std::function<void()> pressed);
    ~HotKey();
    HotKey(const HotKey&) = delete;
    HotKey& operator=(const HotKey&) = delete;

    // False if another app uses it.
    [[nodiscard]] bool isOurs() const noexcept { return isOurs_; }
    [[nodiscard]] HWND window() const noexcept { return window_; }

private:
    static LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept;

    std::function<void()> pressed_;
    HWND window_ = nullptr;
    bool isOurs_ = false;
};

}  // namespace snip::keys
