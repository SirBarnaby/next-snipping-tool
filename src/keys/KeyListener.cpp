#include "keys/KeyListener.h"

#include "win/Handle.h"

#include <system_error>
#include <utility>

namespace snip::keys {

namespace {

// On the keys we send ourselves, so that we don't listen to them.
constexpr ULONG_PTR OurMark = 0x534E4950;
constexpr UINT StartAgain = WM_APP;
// Windows has given a key away by itself if we hear of it this late.
constexpr DWORD TooLateMs = 200;

// Windows calls the listener on the thread that made it, so each thread finds its own here.
thread_local KeyListener* listener = nullptr;

bool isDown(int key) noexcept {
    return GetAsyncKeyState(key) < 0;
}

// Whether either of two keys is held, not counting the one that is being heard.
bool eitherHeld(DWORD left, DWORD right, DWORD heard) noexcept {
    return (heard != left && isDown(static_cast<int>(left))) || (heard != right && isDown(static_cast<int>(right)));
}

}  // namespace

KeyListener::KeyListener(std::function<void(KeyAction)> heard, std::function<void()> stuck, SilentKey silentKey)
    : heard_(std::move(heard)), stuck_(std::move(stuck)), silentKey_(silentKey) {
    const Handle started(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!started) {
        throwLastError("CreateEvent");
    }
    thread_ = std::thread([this, event = started.get()] { run(event); });
    WaitForSingleObject(started.get(), INFINITE);
    if (startError_ != ERROR_SUCCESS) {
        thread_.join();
        throw std::system_error(static_cast<int>(startError_), std::system_category(), "SetWindowsHookEx");
    }
}

KeyListener::~KeyListener() {
    PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
    thread_.join();
}

void KeyListener::startAgain() noexcept {
    PostThreadMessageW(threadId_, StartAgain, 0, 0);
}

void KeyListener::run(HANDLE started) noexcept {
    listener = this;
    threadId_ = GetCurrentThreadId();
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);  // so that messages can be posted to it
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0);
    startError_ = hook ? ERROR_SUCCESS : GetLastError();
    SetEvent(started);
    if (!hook) {
        return;
    }
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (message.message == StartAgain && !message.hwnd) {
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
        if (key.dwExtraInfo != OurMark && listener->takes(key)) {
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
    const std::chrono::milliseconds time(key.time);
    const KeyEvent event{.key = static_cast<std::uint8_t>(key.vkCode),
                         .down = (key.flags & LLKHF_UP) == 0,
                         .extended = (key.flags & LLKHF_EXTENDED) != 0,
                         .numLock = (GetKeyState(VK_NUMLOCK) & 1) != 0,
                         .win = eitherHeld(VK_LWIN, VK_RWIN, key.vkCode),
                         .shift = eitherHeld(VK_LSHIFT, VK_RSHIFT, key.vkCode),
                         .ctrl = eitherHeld(VK_LCONTROL, VK_RCONTROL, key.vkCode),
                         .alt = eitherHeld(VK_LMENU, VK_RMENU, key.vkCode),
                         .time = time};
    const bool answers = watch_.isAnswering(answered_, time);
    const auto decision = keys_.hear(event, {.ready = ready_ && answers, .open = open_ && answers});
    if (decision.hideFromStart) {
        hideFromStart();
    }
    if (decision.action) {
        watch_.asked(time);
        if (timer_ == 0) {
            timer_ = SetTimer(nullptr, 0, static_cast<UINT>(AnswerWatch::Patience.count()), nullptr);
        }
        heard_(*decision.action);
    }
    return decision.take;
}

void KeyListener::hideFromStart() const noexcept {
    INPUT keys[2]{};
    for (INPUT& input : keys) {
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = silentKey_.key;
        input.ki.dwExtraInfo = OurMark;
    }
    keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (silentKey_.press) {
        SendInput(2, keys, sizeof(INPUT));
    } else {
        SendInput(1, &keys[1], sizeof(INPUT));
    }
}

}  // namespace snip::keys
