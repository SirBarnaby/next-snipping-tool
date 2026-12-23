#pragma once

#include "core/Rect.h"

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

namespace snip::recorder {

// What Narrator and other programs for accessibility get to know about the bar, through UI
// Automation. They may ask on any thread, so they are answered from a copy.
class BarAutomation {
public:
    struct Item {
        std::wstring name;
        std::wstring value;  // for numbers, which are only read when someone asks
        bool isButton = false;
        Rect place;  // in the bar
    };

    // When a button is pressed this way, the window gets `pressMessage` with the place of the
    // button among the items.
    BarAutomation(HWND window, UINT pressMessage);
    ~BarAutomation();
    BarAutomation(const BarAutomation&) = delete;
    BarAutomation& operator=(const BarAutomation&) = delete;

    // For WM_GETOBJECT.
    [[nodiscard]] LRESULT answer(WPARAM first, LPARAM second) const;
    void update(std::vector<Item> items);
    // Says it once, whatever Narrator is on.
    void say(std::wstring_view words) const;

private:
    struct Parts;
    std::unique_ptr<Parts> parts_;
};

}  // namespace snip::recorder
