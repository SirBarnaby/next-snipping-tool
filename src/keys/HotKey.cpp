#include "keys/HotKey.h"

#include "win/HiddenWindow.h"

#include <utility>

namespace snip::keys {

namespace {

UINT modifiersOf(const Shortcut& keys) noexcept {
    return MOD_NOREPEAT | (keys.win ? MOD_WIN : 0U) | (keys.ctrl ? MOD_CONTROL : 0U) | (keys.alt ? MOD_ALT : 0U) |
           (keys.shift ? MOD_SHIFT : 0U);
}

}  // namespace

HotKey::HotKey(const Shortcut& keys, std::function<void()> pressed)
    : pressed_(std::move(pressed)),
      window_(makeHiddenWindow(L"SnippingHotKey", windowProcOf<HotKey, &HotKey::handle>, this, Hears::Messages)),
      isOurs_(RegisterHotKey(window_, 1, modifiersOf(keys), keys.key) != FALSE) {}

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

bool isFree(const Shortcut& keys) {
    return HotKey(keys, [] {}).isOurs();
}

}  // namespace snip::keys
