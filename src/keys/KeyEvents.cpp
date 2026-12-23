#include "keys/KeyEvents.h"

namespace snip::keys {

namespace {

// On the keys we send ourselves, so that we don't listen to them.
constexpr ULONG_PTR OurMark = 0x534E4950;

bool isDown(int key) noexcept {
    return GetAsyncKeyState(key) < 0;
}

// Whether either of two keys is held, not counting the one that is being heard.
bool eitherHeld(DWORD left, DWORD right, DWORD heard) noexcept {
    return (heard != left && isDown(static_cast<int>(left))) || (heard != right && isDown(static_cast<int>(right)));
}

}  // namespace

KeyEvent readKey(const KBDLLHOOKSTRUCT& key) noexcept {
    return {.key = static_cast<std::uint8_t>(key.vkCode),
            .down = (key.flags & LLKHF_UP) == 0,
            .extended = (key.flags & LLKHF_EXTENDED) != 0,
            .numLock = (GetKeyState(VK_NUMLOCK) & 1) != 0,
            .win = eitherHeld(VK_LWIN, VK_RWIN, key.vkCode),
            .shift = eitherHeld(VK_LSHIFT, VK_RSHIFT, key.vkCode),
            .ctrl = eitherHeld(VK_LCONTROL, VK_RCONTROL, key.vkCode),
            .alt = eitherHeld(VK_LMENU, VK_RMENU, key.vkCode),
            .time = std::chrono::milliseconds(key.time)};
}

void hideFromStart(const SilentKey& silentKey) noexcept {
    INPUT keys[2]{};
    for (INPUT& input : keys) {
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = silentKey.key;
        input.ki.dwExtraInfo = OurMark;
    }
    keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (silentKey.press) {
        SendInput(2, keys, sizeof(INPUT));
    } else {
        SendInput(1, &keys[1], sizeof(INPUT));
    }
}

bool isSilentKey(const KBDLLHOOKSTRUCT& key) noexcept {
    return key.dwExtraInfo == OurMark;
}

}  // namespace snip::keys
