#include "keys/HotKey.h"

#include "win/HiddenWindow.h"

#include <utility>

namespace snip::keys {

HotKey::HotKey(UINT modifiers, UINT key, std::function<void()> pressed)
    : pressed_(std::move(pressed)),
      window_(makeHiddenWindow(L"SnippingHotKey", onMessage, this, Hears::Messages)),
      isOurs_(RegisterHotKey(window_, 1, modifiers | MOD_NOREPEAT, key) != FALSE) {}

HotKey::~HotKey() {
    DestroyWindow(window_);  // which also gives the shortcut back
}

LRESULT CALLBACK HotKey::onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    auto* const self = reinterpret_cast<HotKey*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message != WM_HOTKEY || !self) {
        return DefWindowProcW(window, message, wide, data);
    }
    try {
        self->pressed_();
    } catch (...) {
        // Nothing may leave a window procedure.
    }
    return 0;
}

}  // namespace snip::keys
