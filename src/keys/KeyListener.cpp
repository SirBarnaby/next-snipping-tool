#include "keys/KeyListener.h"

#include <system_error>
#include <utility>

namespace snip::keys {

namespace {

constexpr UINT StartAgain = WM_APP;
// Windows has given a key away by itself if we hear of it this late.
constexpr DWORD TooLateMs = 200;

// Windows calls the listener on the thread that made it, so each thread finds its own here.
thread_local KeyListener* listener = nullptr;

}  // namespace

KeyListener::KeyListener(Heard heard, std::function<void()> stuck, SilentKey silentKey)
    : heard_(std::move(heard)), stuck_(std::move(stuck)), silentKey_(silentKey) {
    std::promise<DWORD> started;
    auto error = started.get_future();
    thread_ = std::thread([this, promise = std::move(started)]() mutable { run(std::move(promise)); });
    if (const DWORD code = error.get(); code != ERROR_SUCCESS) {
        thread_.join();
        throw std::system_error(static_cast<int>(code), std::system_category(), "SetWindowsHookEx");
    }
}

KeyListener::~KeyListener() {
    PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
    thread_.join();
}

void KeyListener::startAgain() noexcept {
    PostThreadMessageW(threadId_, StartAgain, 0, 0);
}

void KeyListener::run(std::promise<DWORD> started) noexcept {
    listener = this;
    threadId_ = GetCurrentThreadId();
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);  // so that messages can be posted to it
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0);
    started.set_value(hook ? ERROR_SUCCESS : GetLastError());
    if (!hook) {
        return;
    }
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (message.message == StartAgain) {
            // The new one first, so that no key is missed in between.
            if (HHOOK next = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0)) {
                UnhookWindowsHookEx(std::exchange(hook, next));
            }
            keys_.forget();
        } else if (message.message == WM_TIMER && message.wParam == timer_) {
            checkAnswers();
        }
    }
    UnhookWindowsHookEx(hook);
}

void KeyListener::checkAnswers() noexcept {
    const bool stuck = watch_.isStuck(answered_, std::chrono::milliseconds(GetTickCount()));
    if (stuck || !watch_.isWaiting(answered_)) {
        KillTimer(nullptr, std::exchange(timer_, 0));
    }
    if (stuck) {
        stuck_();
    }
}

LRESULT CALLBACK KeyListener::onKey(int code, WPARAM message, LPARAM data) noexcept {
    if (code == HC_ACTION) {
        const auto& key = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
        if (!isSilentKey(key) && listener->takes(key)) {
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}

bool KeyListener::takes(const KBDLLHOOKSTRUCT& key) noexcept {
    const DWORD now = GetTickCount();
    if (now - key.time > TooLateMs && now >= key.time) {
        startAgain();
        return false;
    }
    const KeyEvent event = readKey(key);
    auto view = watch_.view(ready_, open_, answered_, event.time);
    view.shortcut = shortcutFrom(shortcut_).value_or(Shortcut{.isOn = false});
    const auto decision = keys_.hear(event, view);
    // The action first, since a person waits for it. Everything else fits in before Win goes up.
    if (decision.action) {
        heard_(*decision.action, watch_.asked(decision.action->kind, event.time));
    }
    if (decision.hideFromStart) {
        hideFromStart(silentKey_);
    }
    if (decision.action && timer_ == 0) {
        timer_ = SetTimer(nullptr, 0, static_cast<UINT>(ViewWatch::Patience.count()), nullptr);
    }
    return decision.take;
}

}  // namespace snip::keys
