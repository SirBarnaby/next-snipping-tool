#pragma once

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace snip {

// Calls back once each time that Windows puts the screen together, for as long as something of ours moves.
// That is as often as the screen shows a new picture, at 60 Hz as well as at 240. Whoever moves something goes by
// the clock and not by the number of calls, because on a busy PC some are left out.
//
// What graphics::Composition shows needs none of this. Windows moves that by itself.
class Redraws {
public:
    // Belongs to the thread that makes it, which must handle its window messages. The calls come there.
    explicit Redraws(std::function<void()> each);
    ~Redraws();
    Redraws(const Redraws&) = delete;
    Redraws& operator=(const Redraws&) = delete;

    void start();
    void stop() noexcept;  // no call comes after this
    [[nodiscard]] bool isRunning() const noexcept { return isRunning_; }

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);
    void wait(const std::stop_token& stop);

    std::function<void()> each_;
    HWND window_ = nullptr;
    std::atomic<bool> isRunning_ = false;
    std::atomic<bool> isOnItsWay_ = false;  // a call that hasn't been dealt with yet
    std::mutex mutex_;
    std::condition_variable_any changed_;
    std::optional<std::jthread> thread_;  // from the first start() on
};

}  // namespace snip
