#pragma once

#include "core/Rect.h"

#include <windows.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace snip::ui {

// What Narrator and other programs for accessibility get to know about a window that we draw
// ourselves, through UI Automation. They may ask on any thread, so they are answered from a copy.
class WindowAutomation {
public:
    struct Item {
        std::wstring name;
        std::wstring value;  // for numbers, which are only read when someone asks
        bool isButton = false;
        bool isChosen = false;  // a button that stays pressed
        Rect place;             // in the window
    };

    // `name` is that of the whole window. When a button is pressed this way, the window gets
    // `pressMessage` with the place of the button among the items.
    WindowAutomation(HWND window, UINT pressMessage, std::wstring name);
    ~WindowAutomation();
    WindowAutomation(const WindowAutomation&) = delete;
    WindowAutomation& operator=(const WindowAutomation&) = delete;

    // For WM_GETOBJECT.
    [[nodiscard]] LRESULT answer(WPARAM first, LPARAM second) const;
    void update(std::vector<Item> items);
    // Says it once, whatever Narrator is on.
    void say(std::wstring_view words) const;

private:
    struct Parts;
    std::unique_ptr<Parts> parts_;
};

}  // namespace snip::ui
