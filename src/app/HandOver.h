#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

namespace snip::app {

// For when the snip view hangs, and with it a dimmed picture over every screen. Takes that away,
// starts the program once more, saves a recording that runs, and ends this process. All of it on a
// thread of its own, since any other can be the one that hangs.
class HandOver {
public:
    struct Doors {
        std::function<void()> takeAway;  // what hangs, off the screen
        // Does something on the app's thread, if that still goes on.
        std::function<void(std::function<void()> work)> onAppsThread;
        std::function<void()> letGo;  // there: everything that only one process can have
        std::function<void()> startNext;
        std::function<void(std::chrono::milliseconds longest)> rescue;  // the recording
        std::function<void()> end;                                      // this process
    };
    static constexpr std::chrono::milliseconds LongestForLettingGo{2500};
    static constexpr std::chrono::milliseconds LongestForRescue{30000};
    // If the app's thread hangs too, the next process can't begin before this one has ended.
    static constexpr std::chrono::milliseconds LongestIfAllHangs{3000};

    HandOver(Doors doors, std::wstring apart) : doors_(std::move(doors)), apart_(std::move(apart)) {}
    ~HandOver();
    HandOver(const HandOver&) = delete;
    HandOver& operator=(const HandOver&) = delete;

    // From any thread. Only the first time counts.
    void begin();

private:
    void run() noexcept;

    Doors doors_;
    std::wstring apart_;
    std::atomic<bool> hasBegun_ = false;
    std::thread thread_;
};

// The other end of it. Tells when the process before this one has ended, if that still saves a
// recording. It has none to find before.
class AfterHandOver {
public:
    // `hasEnded` is called once, on any thread.
    AfterHandOver(std::function<void()> hasEnded, const std::wstring& apart);
    ~AfterHandOver();
    AfterHandOver(const AfterHandOver&) = delete;
    AfterHandOver& operator=(const AfterHandOver&) = delete;

private:
    std::function<void()> hasEnded_;
    Handle before_;
    HANDLE wait_ = nullptr;
};

}  // namespace snip::app
