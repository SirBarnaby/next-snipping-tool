#pragma once

#include "Check.h"
#include "controls/Xaml.h"

#include <windows.h>

#include <initializer_list>

// What a window with Windows' controls gets from a person, though it is unseen and nobody is there.
// Nothing of it leaves this program.
namespace snip::test {

// A key as Windows sends it to the window that has the focus.
inline void pressKey(HWND window, WORD key, std::initializer_list<int> held = {}) {
    const HWND focused = GetFocus();
    CHECK(focused != nullptr && (focused == window || IsChild(window, focused)));
    BYTE keys[256]{};
    for (const int each : held) {
        keys[each] = 0x80;
    }
    SetKeyboardState(keys);  // only for this thread
    const auto scan = static_cast<LPARAM>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC)) << 16 | LPARAM{1} << 24;
    PostMessageW(focused, WM_KEYDOWN, key, scan | 1);
    PostMessageW(focused, WM_KEYUP, key, scan | 1 | LPARAM{3} << 30);
}

// What Windows does after a click that no control has taken for itself: the scrolling area that it puts
// around all of them gets the focus. The click can't be sent, because the controls get the mouse
// straight from Windows.
inline void clickOnNothing(const winrt::Windows::UI::Xaml::DependencyObject& content) {
    namespace xaml = winrt::Windows::UI::Xaml;
    xaml::Controls::ScrollViewer around{nullptr};
    for (auto each = content; each; each = xaml::Media::VisualTreeHelper::GetParent(each)) {
        if (const auto found = each.try_as<xaml::Controls::ScrollViewer>()) {
            around = found;
        }
    }
    CHECK(around != nullptr);
    if (around) {
        CHECK(around.Focus(xaml::FocusState::Pointer) && around.FocusState() == xaml::FocusState::Pointer);
    }
}

}  // namespace snip::test
