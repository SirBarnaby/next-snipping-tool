#pragma once

#include "core/Saving.h"
#include "link/Message.h"

#include <windows.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <utility>

namespace snip::app {

// What was asked for in a window for drawing that is to show something else from then on: a new snip, or a file of the
// person's. That window hears what became of it. It ends once the other one has a window of its own, and goes on
// if there is none.
class NewSnips {
public:
    using Tell = std::function<void(HWND window, const link::Message& message)>;
    // That window, and the moment at which its own snip was taken.
    struct Asks {
        HWND window;
        std::uint64_t taken;
    };

    explicit NewSnips(Tell tell) : tell_(std::move(tell)) {}

    // ---- A new one, which the person has yet to take

    void asked(const Asks& asks) {
        if (asks_ && asks_->window != asks.window) {
            tell(*asks_, What::NoSnipTaken);  // the one before has waited in vain
        }
        asks_ = asks;
        comesLater_ = false;
    }
    [[nodiscard]] bool isWanted() const noexcept { return asks_.has_value(); }
    // The person wants to take it after a moment. What they choose in is closed until then.
    void comesLater() noexcept { comesLater_ = asks_.has_value(); }
    void choosingEnds() {
        if (!std::exchange(comesLater_, false) && asks_) {
            tell(*std::exchange(asks_, std::nullopt), What::NoSnipTaken);
        }
    }
    void isTaken(SnipNumber snip) {
        if (asks_) {
            isThere(snip, *std::exchange(asks_, std::nullopt));
        }
        comesLater_ = false;
    }

    // ---- This one is there, and gets a window

    void isThere(SnipNumber snip, const Asks& asks) { replaced_.insert_or_assign(snip, asks); }
    void hasWindow(SnipNumber snip) { settle(snip, What::SnipTaken); }
    void hasNoWindow(SnipNumber snip) { settle(snip, What::NoSnipTaken); }

private:
    using What = link::Message::What;

    void settle(SnipNumber snip, What what) {
        if (const auto one = replaced_.extract(snip)) {
            tell(one.mapped(), what);
        }
    }
    void tell(const Asks& whom, What what) { tell_(whom.window, {.what = what, .recording = whom.taken, .isSnip = true}); }

    Tell tell_;
    std::optional<Asks> asks_;
    bool comesLater_ = false;
    std::map<SnipNumber, Asks> replaced_;  // by this one
};

}  // namespace snip::app
