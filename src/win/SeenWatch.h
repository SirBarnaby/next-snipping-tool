#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <functional>
#include <vector>

namespace snip {

// Whether people can see anything of a window: not if others cover all of it, and not while it is
// on another desktop. In doubt they can. That the screen is off or locked is not looked at here.
[[nodiscard]] bool isSeen(HWND window);

// Tells whoever moves something in a window when nobody sees it, so that it can rest.
class SeenWatch {
public:
    // `changed` is called on the thread that makes this, which must handle window messages.
    SeenWatch(HWND window, std::function<void()> changed);
    ~SeenWatch();
    SeenWatch(const SeenWatch&) = delete;
    SeenWatch& operator=(const SeenWatch&) = delete;

    [[nodiscard]] bool isSeen() const noexcept { return isSeen_; }
    // For whenever something moves in it. It looks once a second at most. From when nobody sees it
    // until somebody does, it hears of other windows by itself and this isn't needed.
    void look();

private:
    static void CALLBACK onEvent(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD time);
    void lookNow();

    HWND window_;
    std::function<void()> changed_;
    bool isSeen_ = true;
    ULONGLONG lookedAt_ = 0;
    std::vector<Owned<HWINEVENTHOOK, UnhookWinEvent>> hooks_;  // only while nobody sees it
};

}  // namespace snip
