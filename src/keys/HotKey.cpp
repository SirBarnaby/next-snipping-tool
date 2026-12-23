#include "keys/HotKey.h"

#include "win/HiddenWindow.h"

#include <utility>

namespace snip::keys {

HotKey::HotKey(UINT modifiers, UINT key, std::function<void()> pressed)
    : pressed_(std::move(pressed)),
      window_(makeHiddenWindow(L"SnippingHotKey", windowProcOf<HotKey, &HotKey::handle>, this, Hears::Messages)),
      isOurs_(RegisterHotKey(window_, 1, modifiers | MOD_NOREPEAT, key) != FALSE) {}

HotKey::~HotKey() {
    DestroyWindow(window_);  // which also gives the shortcut back
}

LRESULT HotKey::handle(UINT message, WPARAM wide, LPARAM data) {
    if (message != WM_HOTKEY) {
        return DefWindowProcW(window_, message, wide, data);
    }
    pressed_();
    return 0;
}

}  // namespace snip::keys
