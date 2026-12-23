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
    : drawing_(drawing), snip_(snip), saved_(std::move(saved)), doors_(std::move(doors)) {}

void DrawLife::save(Time now) {
    // Without changes there is only something to do if the snip has no file yet.
    if (drawing_.isChanged() || saved_.place.empty()) {
        ask(What::SaveGif, now);
    } else if (endsWhenTaken_) {
        doors_.end();
    }
}

void DrawLife::copy(Time now) {
    ask(What::CopyGif, now);
}

void DrawLife::ask(What what, Time now) {
    if (waiting_) {
        return;  // one thing after the other. It is a matter of moments
    }
    problem_.reset();
    Waiting next{.message = {.what = what, .recording = snip_, .isSnip = true, .saved = saved_}, .sheet = drawing_.now(), .started = {}};
    // To copy what the app has already, it needs no file from us.
    if (what == What::SaveGif || drawing_.isChanged()) {
        auto written = doors_.write(next.sheet);
        if (const auto* const why = std::get_if<SaveFailure>(&written)) {
            fail(what, *why);
            return;
        }
        next.message.file = std::get<std::wstring>(std::move(written));
    }
    waiting_ = std::move(next);
    reach(now);
}

void DrawLife::reach(Time now) {
    const What what = waiting_->message.what;
    if (doors_.isAppThere() && doors_.send(waiting_->message)) {
        // From here on the file is the app's, and it tells on its own card what goes wrong.
        asked_.push_back({.what = what, .sheet = std::move(waiting_->sheet)});
        waiting_.reset();
        if (endsWhenTaken_ && what == What::SaveGif) {
            doors_.end();
        }
        return;
    }
    if (!waiting_->started) {
        waiting_->started = now;
        if (!doors_.isAppThere()) {
            doors_.startApp();
        }
    } else if (now - *waiting_->started >= LongestStart) {
        if (!waiting_->message.file.empty()) {
            doors_.remove(waiting_->message.file);
        }
        waiting_.reset();
        fail(what, std::nullopt);
    }
}

void DrawLife::fail(What what, std::optional<SaveFailure> why) {
    problem_ = {.what = what == What::CopyGif ? Trouble::CouldNotCopy : Trouble::CouldNotSave, .why = why};
    endsWhenTaken_ = false;  // the window stays, or the drawing would be lost
}

std::optional<DrawLife::Time> DrawLife::goOn(Time now) {
    if (waiting_) {
        reach(now);
    }
    return waiting_ ? std::optional(now + LookAgain) : std::nullopt;
}

void DrawLife::close() {
    // If the app has gone since, it may have taken the drawing with it.
    const bool isTaken = !asked_.empty() && asked_.back().what == What::SaveGif && asked_.back().sheet == drawing_.now() &&
                         !problem_ && doors_.isAppThere();
    if (!drawing_.isChanged() || isTaken) {
        doors_.end();
    } else {
        doors_.askToSave();
    }
}

void DrawLife::answered(Answer answer, Time now) {
    if (answer == Answer::DontSave) {
        doors_.end();
    } else if (answer == Answer::Save) {
        endsWhenTaken_ = true;
        save(now);
    }
}

std::optional<Sheet> DrawLife::answeredSheet(What what) {
    const auto found = std::ranges::find(asked_, what, &Asked::what);
    if (found == asked_.end()) {
        return std::nullopt;
    }
    Sheet sheet = std::move(found->sheet);
    asked_.erase(asked_.begin(), found + 1);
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
            problem_.reset();  // also when the app has tried again by itself
            return true;
        case What::GifCopied:
            if (const auto sheet = answeredSheet(What::CopyGif); sheet && saved_.place.empty()) {
                // The clipboard is all that this snip was ever for, so nothing is left to ask.
                drawing_.saved(*sheet);
            }
            return true;
        case What::GifNotSaved:
            // The app keeps the file and tries again, so the sheet stays asked for.
            problem_ = {.what = !asked_.empty() && asked_.front().what == What::CopyGif ? Trouble::CouldNotCopy
                                                                                        : Trouble::CouldNotSave,
                        .why = message.why};
            if (problem_->what == Trouble::CouldNotCopy) {
                asked_.pop_front();  // nobody tries that again
            }
            return true;
        default: return false;
    }
}

}  // namespace snip::draw
