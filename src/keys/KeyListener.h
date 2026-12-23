#pragma once

#include "core/SnipKeys.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <thread>

namespace snip::keys {

// The key that keeps Start closed after a shortcut with Win. It means nothing to Windows.
struct SilentKey {
    WORD key = 0xE8;
    bool press = true;  // or only let it go, as PowerToys does with 0xFF
};

// Hears every key before any program does and takes the ones that are ours. It changes nothing
// in Windows, so when it ends, also in a crash, Win+Shift+S is Windows' own again.
//
// Never register raw keyboard input in this process, and use no library that does. Reports say
// that Windows then stops calling the listener while a window of ours has the focus.
class KeyListener {
public:
    using Heard = std::function<void(KeyAction action, std::uint32_t number)>;

    // Both are called on the listener's thread. `heard` may only pass the action on, because the
    // whole PC waits for the key. `stuck` comes once if answers stay away for three seconds. The
    // program should then start itself again, which takes a dimmed picture off the screen.
    KeyListener(Heard heard, std::function<void()> stuck, SilentKey silentKey = {});
    ~KeyListener();
    KeyListener(const KeyListener&) = delete;
    KeyListener& operator=(const KeyListener&) = delete;

    void setReady(bool ready) noexcept { ready_ = ready; }
    void setOpen(bool open) noexcept { open_ = open; }
    // The view is done with this action and all before it. Call setOpen() first if it opens or
    // closes the view. If the answers stop coming, all keys go through.
    void answer(std::uint32_t number) noexcept { answered_ = number; }

    // Windows ends a listener that was slow, without telling. Call this after the PC was locked
    // or asleep.
    void startAgain() noexcept;

private:
    static LRESULT CALLBACK onKey(int code, WPARAM message, LPARAM data) noexcept;
    [[nodiscard]] bool takes(const KBDLLHOOKSTRUCT& key) noexcept;
    void hideFromStart() const noexcept;
    void checkAnswers() noexcept;
    void run(std::promise<DWORD> started) noexcept;

    Heard heard_;
    std::function<void()> stuck_;
    SilentKey silentKey_;
    std::atomic<bool> ready_ = false;
    std::atomic<bool> open_ = false;
    std::atomic<std::uint32_t> answered_ = 0;

    SnipKeys keys_;  // these three only on the thread
    ViewWatch watch_;
    UINT_PTR timer_ = 0;  // only runs while an answer is awaited

    DWORD threadId_ = 0;
    std::thread thread_;
};

}  // namespace snip::keys
