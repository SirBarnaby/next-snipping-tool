#include "keys/KeyChooser.h"

#include "keys/KeyEvents.h"

#include <system_error>
#include <utility>

namespace snip::keys {

namespace {

// Windows calls it on the thread that made it, and there is one at a time.
thread_local KeyChooser* chooser = nullptr;

bool isInFront() noexcept {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

}  // namespace

KeyChooser::KeyChooser(Heard heard)
    : heard_(std::move(heard)), hook_(SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0)) {
    if (!hook_) {
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "SetWindowsHookEx");
    }
    chooser = this;
}

KeyChooser::~KeyChooser() {
    chooser = nullptr;
    UnhookWindowsHookEx(hook_);
}

LRESULT CALLBACK KeyChooser::onKey(int code, WPARAM message, LPARAM data) noexcept {
    if (code == HC_ACTION && chooser) {
        const auto& key = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
        if (!isInFront()) {
            chooser->heard_(std::nullopt);  // the person is typing somewhere else by now
        } else if (!isSilentKey(key)) {
            const auto decision = chooser->keys_.hear(readKey(key));
            if (decision.hideFromStart) {
                hideFromStart();
            }
            if (decision.chosen || decision.isCancelled) {
                chooser->heard_(decision.chosen);
            }
            if (decision.take) {
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}

}  // namespace snip::keys
