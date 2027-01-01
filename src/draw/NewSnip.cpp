#include "draw/NewSnip.h"

#include <utility>

namespace snip::draw {
namespace {

constexpr NewSnip::Time LongestStart{10'000};
constexpr NewSnip::Time LookAgain{100};
constexpr NewSnip::Time IsAppThereStill{1'000};

}  // namespace

void NewSnip::begin(Wanted wanted, Time wait, Time now) {
    wanted_ = std::move(wanted);
    step_ = Step::Waits;
    asksAt_ = now + wait;
    triedAt_.reset();
    doors_.stepAside(wanted_.isNew());
}

std::optional<NewSnip::Time> NewSnip::goOn(Time now) {
    if (step_ == Step::None) {
        return std::nullopt;
    }
    if (step_ == Step::Asked) {
        if (doors_.isAppThere()) {
            return now + IsAppThereStill;
        }
        comeBack();  // nobody is left to say that it is over
        return std::nullopt;
    }
    if (now < asksAt_) {
        return asksAt_;
    }
    if (doors_.isAppThere() && doors_.ask(wanted_)) {
        step_ = Step::Asked;
        return now + IsAppThereStill;
    }
    if (!triedAt_) {
        triedAt_ = now;
        if (!doors_.isAppThere()) {
            doors_.startApp();
        }
    } else if (now - *triedAt_ >= LongestStart) {
        comeBack();
        return std::nullopt;
    }
    return now + LookAgain;
}

bool NewSnip::hear(link::Message::What what) {
    using What = link::Message::What;
    if (what != What::SnipTaken && what != What::NoSnipTaken) {
        return false;
    }
    if (step_ == Step::Asked) {
        if (what == What::SnipTaken) {
            step_ = Step::None;
            doors_.end();
        } else {
            comeBack();
        }
    }
    return true;
}

void NewSnip::comeBack() {
    step_ = Step::None;
    doors_.comeBack(wanted_);
}

}  // namespace snip::draw
