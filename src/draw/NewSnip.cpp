#include "draw/NewSnip.h"

namespace snip::draw {
namespace {

constexpr NewSnip::Time LongestStart{10'000};
constexpr NewSnip::Time LookAgain{100};
constexpr NewSnip::Time IsAppThereStill{1'000};

}  // namespace

void NewSnip::begin(Time wait, Time now) {
    step_ = Step::Waits;
    asksAt_ = now + wait;
    triedAt_.reset();
    doors_.hide();
}

std::optional<NewSnip::Time> NewSnip::goOn(Time now) {
    if (step_ == Step::None) {
        return std::nullopt;
    }
    if (step_ == Step::Chosen) {
        if (doors_.isAppThere()) {
            return now + IsAppThereStill;
        }
        comeBack();  // nobody is left to say that it is over
        return std::nullopt;
    }
    if (now < asksAt_) {
        return asksAt_;
    }
    if (doors_.isAppThere() && doors_.ask()) {
        step_ = Step::Chosen;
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
    if (step_ == Step::Chosen) {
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
    doors_.comeBack();
}

}  // namespace snip::draw
