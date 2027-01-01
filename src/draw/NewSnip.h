#pragma once

#include "link/Message.h"

#include <chrono>
#include <functional>
#include <optional>

namespace snip::draw {

// Another snip, asked for in the window for drawing. The window is out of the way until then. It comes back as it was
// if there is none, and ends once the new one has a window. Where that is, is up to the app.
class NewSnip {
public:
    using Time = std::chrono::milliseconds;

    // What it needs. Each is called on the thread of the window.
    struct Doors {
        std::function<void()> hide;
        std::function<void()> comeBack;
        std::function<void()> end;
        std::function<bool()> isAppThere;
        std::function<bool()> ask;       // whether the app takes one now
        std::function<void()> startApp;  // it is there a little later, or not
    };

    explicit NewSnip(Doors doors) : doors_(std::move(doors)) {}

    void begin(Time wait, Time now);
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
        Chosen,  // by the person, right now
    };
    void comeBack();

    Doors doors_;
    Step step_ = Step::None;
    Time asksAt_{};
    std::optional<Time> triedAt_;  // for the first time
};

}  // namespace snip::draw
