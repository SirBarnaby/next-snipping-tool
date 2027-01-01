#pragma once

#include "core/Saving.h"
#include "link/Message.h"

#include <chrono>
#include <functional>
#include <optional>

namespace snip::draw {

// Another snip that was asked for in the window for drawing: a new one, or a file. The window ends once the other one
// has a window, and goes on as it was if there is none. Where the other one is, is up to the app.
class NewSnip {
public:
    using Time = std::chrono::milliseconds;

    struct Wanted {
        link::Message::What what = link::Message::What::TakeSnip;
        SavedFile file = {};  // to open

        [[nodiscard]] bool isNew() const noexcept { return what == link::Message::What::TakeSnip; }
    };

    // What it needs. Each is called on the thread of the window.
    struct Doors {
        // It gives up its place, and for a new one it isn't to be seen either.
        std::function<void(bool isHidden)> stepAside;
        std::function<void(const Wanted& wanted)> comeBack;  // since there was none
        std::function<void()> end;
        std::function<bool()> isAppThere;
        std::function<bool(const Wanted& wanted)> ask;  // whether the app does it now
        std::function<void()> startApp;                 // it is there a little later, or not
    };

    explicit NewSnip(Doors doors) : doors_(std::move(doors)) {}

    void begin(Wanted wanted, Time wait, Time now);
    // Goes on with it. Call it again at the time it returns, if any.
    std::optional<Time> goOn(Time now);
    // Whether that was about this.
    bool hear(link::Message::What what);
    // The window was brought back by something else.
    void forget() noexcept { step_ = Step::None; }
    [[nodiscard]] bool isAway() const noexcept { return step_ != Step::None; }

private:
    enum class Step {
        None,
        Waits,   // for its time, or for the app
        Asked,   // and the person or the app has yet to do it
    };
    void comeBack();

    Doors doors_;
    Wanted wanted_;
    Step step_ = Step::None;
    Time asksAt_{};
    std::optional<Time> triedAt_;  // for the first time
};

}  // namespace snip::draw
