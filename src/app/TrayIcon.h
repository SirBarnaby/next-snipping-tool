#pragma once

#include "core/TrayMenu.h"
#include "win/Handle.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace snip::app {

using Icon = Owned<HICON, DestroyIcon>;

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
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);
    void openMenu(POINT at);
    void tellWindows(DWORD what) noexcept;

    std::function<std::vector<TrayItem>()> ask_;
    std::function<void(const TrayItem&)> chosen_;
    HWND window_ = nullptr;
    // What the icon depends on. It hardly ever changes, though the app asks for it after each snip.
    struct Drawn {
        int size = 0;
        look::Color ink;
        look::Color accent;
        bool hasMark = false;

        friend bool operator==(const Drawn&, const Drawn&) = default;
    };
    Icon icon_;
    Drawn drawn_;
    std::wstring tip_;
    bool isShown_ = false;
    bool isDark_ = false;  // the menu
};

}  // namespace snip::app
