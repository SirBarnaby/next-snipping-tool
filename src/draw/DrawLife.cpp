#include "draw/DrawLife.h"

#include <algorithm>
#include <utility>

namespace snip::draw {

using What = link::Message::What;

namespace {

constexpr DrawLife::Time LongestStart{10'000};
constexpr DrawLife::Time LookAgain{100};

}  // namespace

DrawLife::DrawLife(Drawing& drawing, std::uint64_t snip, link::Message::Saved saved, Doors doors)
    : drawing_(drawing), snip_(snip), saved_(std::move(saved)), doors_(std::move(doors)), copiedAs_(drawing.now()) {}

void DrawLife::save(Time now) {
    if (hasPlace() || choosePlace()) {
        ask(What::SaveGif, now);
        settle(now);
    }
}

void DrawLife::saveAs(Time now) {
    if (choosePlace()) {
        ask(What::SaveGif, now);
        settle(now);
    }
}

bool DrawLife::choosePlace() {
    // Everything goes on while Windows' own window for it is open.
    if (std::exchange(isChoosing_, true)) {
        return false;
    }
    auto place = doors_.choosePlace(saved_.place);
    isChoosing_ = false;
    if (place) {
        target_ = *std::move(place);
    }
    return place.has_value();
}

void DrawLife::copy(Time now) {
    ask(What::CopyGif, now);
    settle(now);
}

void DrawLife::pin(Time now) {
    ask(What::PinSnip, now);
    settle(now);
}

void DrawLife::ask(What what, Time now) {
    if (!waiting_) {
        begin(what, now);
    } else if (waiting_->message.what != what || waiting_->sheet != drawing_.now() || waiting_->message.target != target_) {
        // One thing after the other, but nothing that was wished for may be forgotten.
        if (std::ranges::find(wanted_, what) == wanted_.end()) {
            wanted_.push_back(what);
        }
    }
}

void DrawLife::begin(What what, Time now) {
    // Without changes there is only something to save if the snip has no file yet.
    if (what == What::SaveGif && !drawing_.isChanged() && target_.empty() && !saved_.place.empty()) {
        return;
    }
    problem_.reset();
    Waiting next{.message = messageFor(what), .sheet = drawing_.now(), .started = {}};
    // Also to copy one without changes. The app may have another version by now, and this is quick.
    auto written = doors_.write(next.sheet);
    if (const auto* const why = std::get_if<std::optional<SaveFailure>>(&written)) {
        fail(what, *why);
        return;
    }
    next.message.file = std::get<std::wstring>(std::move(written));
    waiting_ = std::move(next);
    reach(now);
}

link::Message DrawLife::messageFor(What what) const {
    return {.what = what, .recording = snip_, .isSnip = true, .target = what == What::SaveGif ? target_ : std::wstring{}, .saved = saved_};
}

// Nobody has asked for it, so nothing is said if it can't be done.
void DrawLife::renewCopy() {
    if (renewing_) {
        renewsAgain_ = true;
        return;
    }
    // Without a file it is only the question whether the snip is still there. Most of the time nothing has to be drawn then.
    if (drawing_.now() != copiedAs_ && !waiting_ && doors_.isAppThere() && doors_.send(messageFor(What::RenewCopy))) {
        renewing_ = drawing_.now();
        doors_.writeAside(*renewing_);
    }
}

void DrawLife::hasWritten(const Written& written, Time now) {
    const Sheet sheet = *std::exchange(renewing_, std::nullopt);
    if (const auto* const file = std::get_if<std::wstring>(&written)) {
        link::Message message = messageFor(What::RenewCopy);
        message.file = *file;
        const bool isWanted = sheet == drawing_.now() && sheet != copiedAs_ && !waiting_;
        if (isWanted && doors_.send(message)) {
            copiedAs_ = sheet;
            asked_.push_back({.what = What::RenewCopy, .sheet = sheet});
        } else {
            doors_.remove(*file);  // or something else is on the clipboard by now
        }
    }
    if (std::exchange(renewsAgain_, false)) {
        renewCopy();
    }
    settle(now);
}

void DrawLife::reach(Time now) {
    const What what = waiting_->message.what;
    if (doors_.isAppThere() && doors_.send(waiting_->message)) {
        // From here on the file is the app's, and it tells on its own card what goes wrong.
        if (what == What::SaveGif) {
            // This one takes the place of any that the app was still trying to save.
            std::erase_if(asked_, [](const Asked& each) { return each.hasFailed; });
        } else if (what == What::CopyGif) {
            copiedAs_ = waiting_->sheet;
        }
        asked_.push_back({.what = what, .sheet = std::move(waiting_->sheet)});
        waiting_.reset();
        return;
    }
    if (!waiting_->started) {
        waiting_->started = now;
        if (!doors_.isAppThere()) {
            doors_.startApp();
        }
    } else if (now - *waiting_->started >= LongestStart) {
        doors_.remove(waiting_->message.file);
        waiting_.reset();
        // None of the rest would get there either, and a drawing that isn't saved matters most.
        const bool wasToSave = std::ranges::find(wanted_, What::SaveGif) != wanted_.end();
        fail(wasToSave ? What::SaveGif : what, std::nullopt);
    }
}

void DrawLife::fail(What what, std::optional<SaveFailure> why) {
    const Trouble trouble = what == What::CopyGif ? Trouble::CouldNotCopy : what == What::PinSnip ? Trouble::CouldNotPin : Trouble::CouldNotSave;
    problem_ = {.what = trouble, .why = why};
    wanted_.clear();
    ending_ = Ending::No;  // the window stays, or the drawing would be lost
}

void DrawLife::settle(Time now) {
    while (!waiting_ && !wanted_.empty()) {
        const What next = wanted_.front();
        wanted_.pop_front();
        begin(next, now);
    }
    if (ending_ != Ending::No && !waiting_ && !renewing_) {
        // More may have been drawn while the app was starting.
        const bool asks = std::exchange(ending_, Ending::No) == Ending::WhenSafe && hasUnsaved();
        asks ? doors_.askToSave() : finish();
    }
}

void DrawLife::finish() {
    if (const auto then = std::exchange(then_, {})) {
        then();
    } else {
        doors_.end();
    }
}

std::optional<DrawLife::Time> DrawLife::goOn(Time now) {
    if (waiting_) {
        reach(now);
        settle(now);
    }
    return waiting_ ? std::optional(now + LookAgain) : std::nullopt;
}

bool DrawLife::hasUnsaved() const {
    // If the app has gone since, it may have taken the drawing with it. One that it couldn't save
    // yet is safe there too: it waits for its folder like any other.
    const bool isTaken = doors_.isAppThere() && std::ranges::any_of(asked_, [this](const Asked& each) {
        return each.what == What::SaveGif && each.sheet == drawing_.now();
    });
    return drawing_.isChanged() && !isTaken;
}

void DrawLife::close(std::function<void()> then) {
    then_ = std::move(then);
    if (hasUnsaved()) {
        doors_.askToSave();
    } else if (waiting_ || renewing_) {
        ending_ = Ending::WhenSafe;  // a copy is still on its way
    } else {
        finish();
    }
}

void DrawLife::answered(Answer answer, Time now) {
    ending_ = Ending::No;
    if (answer == Answer::Save) {
        if (hasPlace() || choosePlace()) {
            ending_ = Ending::WhenSafe;
            save(now);
        }
    } else if (answer == Answer::DontSave) {
        std::erase(wanted_, What::SaveGif);
        if (waiting_ && waiting_->message.what == What::SaveGif) {
            doors_.remove(waiting_->message.file);
            waiting_.reset();
        }
        ending_ = Ending::Anyway;  // but a copy still gets there
        settle(now);
    }
}

DrawLife::What DrawLife::copyAsked() const {
    const auto first = std::ranges::find_if(asked_, [](const Asked& each) { return each.what == What::CopyGif || each.what == What::RenewCopy; });
    return first != asked_.end() ? first->what : What::CopyGif;
}

std::optional<Sheet> DrawLife::answeredSheet(What what) {
    const auto found = std::ranges::find(asked_, what, &Asked::what);
    if (found == asked_.end()) {
        return std::nullopt;
    }
    Sheet sheet = std::move(found->sheet);
    const auto place = found - asked_.begin();
    asked_.erase(found);
    // What it still tries to save it hasn't passed over.
    asked_.erase(std::remove_if(asked_.begin(), asked_.begin() + place, [](const Asked& each) { return !each.hasFailed; }),
                 asked_.begin() + place);
    return sheet;
}

bool DrawLife::hear(const link::Message& message) {
    if (!message.isSnip || message.recording != snip_) {
        return false;
    }
    switch (message.what) {
        case What::GifSaved:
            saved_ = message.saved;
            if (const auto sheet = answeredSheet(What::SaveGif)) {
                drawing_.saved(*sheet);
            }
            if (!waiting_ && wanted_.empty() && std::ranges::find(asked_, What::SaveGif, &Asked::what) == asked_.end()) {
                target_.clear();  // it is there, and from now on it is the file of this snip
            }
            problem_.reset();  // also when the app has tried again by itself
            hasFailed_ = false;
            return true;
        case What::GifCopied:
            if (!message.saved.place.empty()) {
                saved_ = message.saved;  // it has got there meanwhile, without what was drawn
            }
            if (const What kind = copyAsked(); const auto sheet = answeredSheet(kind)) {
                if (kind == What::CopyGif && saved_.place.empty() && !goesIntoFolder()) {
                    // The clipboard is all that this snip was ever for, so nothing is left to ask. What gets there by itself
                    // says nothing of the kind.
                    drawing_.saved(*sheet);
                }
                if (kind == What::CopyGif && doors_.copied) {
                    doors_.copied();
                }
            }
            return true;
        case What::GifNotSaved:
            if (message.isCopy) {
                const What kind = copyAsked();
                (void)answeredSheet(kind);  // nobody tries that again
                if (kind == What::CopyGif) {
                    problem_ = {.what = Trouble::CouldNotCopy, .why = message.isLost ? std::optional(message.why) : std::nullopt};
                }
                return true;
            }
            target_.clear();  // so that Save asks for another one
            hasFailed_ = true;
            problem_ = {.what = Trouble::CouldNotSave, .why = message.why};
            if (message.isLost) {
                (void)answeredSheet(What::SaveGif);  // the drawing is only here
            } else if (const auto asked = std::ranges::find(asked_, What::SaveGif, &Asked::what); asked != asked_.end()) {
                asked->hasFailed = true;  // the app has the file and tries again
            }
            return true;
        // It isn't saved by that, so closing the window still asks.
        case What::SnipPinned: (void)answeredSheet(What::PinSnip); return true;
        case What::SnipNotPinned:
            (void)answeredSheet(What::PinSnip);
            problem_ = {.what = Trouble::CouldNotPin, .why = message.why};
            return true;
        default: return false;
    }
}

}  // namespace snip::draw
