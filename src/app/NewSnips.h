#pragma once

#include "core/Saving.h"
#include "link/Message.h"

#include <windows.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

namespace snip::app {

// A new snip that was asked for in the window for drawing on another one. That window is hidden until it hears
// what became of it: it comes back if nothing was taken, and ends once the new snip has a window of its own.
class NewSnips {
public:
    using Tell = std::function<void(HWND window, const link::Message& message)>;
    using What = link::Message::What;

    explicit NewSnips(Tell tell) : tell_(std::move(tell)) {}

    // By the window for the snip that was taken at this moment.
    void asked(HWND window, std::uint64_t taken) {
        if (asks_ && asks_->window != window) {
            tell(asks_, What::NoSnipTaken);  // the one before has waited in vain
        }
        asks_ = {.window = window, .taken = taken};
        comesLater_ = false;
    }
    [[nodiscard]] bool isWanted() const noexcept { return asks_.has_value(); }

    // The person wants to take it after a moment. What they choose in is closed until then.
    void comesLater() noexcept { comesLater_ = asks_.has_value(); }
    void choosingEnds() {
        if (!std::exchange(comesLater_, false)) {
            tell(asks_, What::NoSnipTaken);
        }
    }

    // It was taken at this moment, and is to get a window.
    void isTaken(std::uint64_t taken) {
        tell(replaced_, What::NoSnipTaken);
        replaced_ = std::exchange(asks_, std::nullopt);
        by_ = taken;
        comesLater_ = false;
    }
    void hasWindow(std::uint64_t taken) { settle(taken, What::SnipTaken); }
    void hasNoWindow(std::uint64_t taken) { settle(taken, What::NoSnipTaken); }

private:
    struct Asks {
        HWND window;
        std::uint64_t taken;
    };
    void settle(std::uint64_t taken, What what) {
        if (by_ == taken) {
            tell(replaced_, what);
        }
    }
    void tell(std::optional<Asks>& whom, What what) {
        if (const auto one = std::exchange(whom, std::nullopt)) {
            tell_(one->window, {.what = what, .recording = one->taken, .isSnip = true});
        }
    }

    Tell tell_;
    std::optional<Asks> asks_;
    std::optional<Asks> replaced_;  // by the snip that was taken then
    std::uint64_t by_ = 0;
    bool comesLater_ = false;
};

}  // namespace snip::app
