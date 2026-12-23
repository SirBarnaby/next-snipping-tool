#pragma once

#include "core/TrayMenu.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace snip::app {

struct IconDeleter {
    void operator()(HICON icon) const noexcept { DestroyIcon(icon); }
};
using Icon = std::unique_ptr<std::remove_pointer_t<HICON>, IconDeleter>;

// Drawn like Windows' own icons beside the clock: one color that suits the taskbar. The mark in
// the accent color means that snips are being saved.
[[nodiscard]] Icon drawTrayIcon(int size, const WindowsLook& look, bool hasMark);

// The icon in the notification area. It belongs to the thread that makes it, which must handle
// its window messages.
class TrayIcon {
public:
    // `ask` is called for the menu each time it opens, so it is never out of date.
    TrayIcon(std::function<std::vector<TrayItem>()> ask, std::function<void(const TrayItem&)> chosen);
    ~TrayIcon();
    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    void show(const WindowsLook& look, bool hasMark, const std::wstring& tip);
    void hide() noexcept;

private:
    static LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept;
    void openMenu(POINT at);
    void tellWindows(DWORD what) noexcept;

    std::function<std::vector<TrayItem>()> ask_;
    std::function<void(const TrayItem&)> chosen_;
    HWND window_ = nullptr;
    Icon icon_;
    std::wstring tip_;
    bool isShown_ = false;
};

// Windows takes one & in a menu for the letter to press, so a folder "R&D" needs two.
[[nodiscard]] std::wstring menuWords(const std::wstring& words);

}  // namespace snip::app
