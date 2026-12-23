#pragma once

#include "core/SnipKeys.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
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
    // `heard` is called on the listener's thread, while the whole PC waits for the key. It may
    // only pass the action on.
    explicit KeyListener(std::function<void(KeyAction)> heard, SilentKey silentKey = {});
    ~KeyListener();
    KeyListener(const KeyListener&) = delete;
    KeyListener& operator=(const KeyListener&) = delete;

    void setReady(bool ready) noexcept { ready_ = ready; }
    void setOpen(bool open) noexcept { open_ = open; }
    // To be called once for each action, when it is done with. If the answers stop coming, all
    // keys go through.
    void answer() noexcept { ++answered_; }

    // Windows ends a listener that was slow, without telling. Call this after the PC was locked
    // or asleep.
    void startAgain() noexcept;

private:
    static LRESULT CALLBACK onKey(int code, WPARAM message, LPARAM data) noexcept;
    [[nodiscard]] bool takes(const KBDLLHOOKSTRUCT& key) noexcept;
    void hideFromStart() const noexcept;
    void run(HANDLE started) noexcept;

    std::function<void(KeyAction)> heard_;
    SilentKey silentKey_;
    std::atomic<bool> ready_ = false;
    std::atomic<bool> open_ = false;
    std::atomic<std::uint32_t> answered_ = 0;

    SnipKeys keys_;  // these two only on the thread
    AnswerWatch watch_;

    DWORD startError_ = ERROR_SUCCESS;
    DWORD threadId_ = 0;
    std::thread thread_;
};

}  // namespace snip::keys
