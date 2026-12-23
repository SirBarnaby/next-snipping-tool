#include "core/Saving.h"

#include <algorithm>
#include <utility>

namespace snip {

namespace {

using Button = Card::Button;

Text reason(SaveFailure why) {
    switch (why) {
        case SaveFailure::DiskFull: return Text::DiskFull;
        case SaveFailure::NoPermission: return Text::NoPermission;
        case SaveFailure::DriveGone: return Text::DriveGone;
        case SaveFailure::NetworkGone: return Text::NetworkGone;
        default: return Text::FolderGone;
    }
}

// "One" or "Other", with the number only in the second.
Line counted(std::size_t count, Text one, Text other, std::vector<std::wstring> values = {}) {
    if (count != 1) {
        values.insert(values.begin(), std::to_wstring(count));
    }
    return {.name = count == 1 ? one : other, .values = std::move(values)};
}

}  // namespace

std::wstring Line::words() const {
    std::wstring result(text(name));
    if (!values.empty()) {
        // text() takes a fixed list, and no line has more than two values.
        result = values.size() == 1 ? text(name, {values[0]}) : text(name, {values[0], values[1]});
    }
    return result;
}

void Saving::choose(std::optional<Folder> folder) {
    if (chosen_ == folder) {
        return;
    }
    const auto before = std::exchange(chosen_, std::move(folder));
    if (showing_ == Showing::Failed) {
        // It keeps saying so until it is closed.
        stopped_ = before.value_or(stopped_);
        return;
    }
    if (!chosen_) {
        stopped_ = *before;
        sinceStopping_.clear();
        showing_ = Showing::Stopped;
    } else {
        // The next snip opens a new card, and counts from one.
        showing_ = Showing::Nothing;
        cardCount_ = 0;
    }
}

std::optional<SaveJob> Saving::snipTaken(SnipNumber number) {
    forgetFinished();
    snips_.push_back({.number = number, .state = State::Kept, .folder = {}});
    if (chosen_) {
        if (showing_ != Showing::Failed && (showing_ != Showing::Series || cardFolder_ != *chosen_)) {
            startCount(Showing::Series, *chosen_);
        }
        return save(snips_.back(), *chosen_);
    }
    if (showing_ == Showing::Stopped || showing_ == Showing::AfterStopping) {
        sinceStopping_.push_back(number);
        showing_ = Showing::AfterStopping;
    } else if (showing_ != Showing::Failed) {
        showing_ = Showing::Copied;
    }
    return std::nullopt;
}

void Saving::undoStop() {
    if (showing_ == Showing::Stopped) {
        chosen_ = stopped_;
        startCount(Showing::Nothing, stopped_);
    }
}

std::vector<SaveJob> Saving::saveTheseToo() {
    std::vector<SaveJob> jobs;
    if (showing_ != Showing::AfterStopping) {
        return jobs;
    }
    startCount(Showing::Saved, stopped_);
    for (const SnipNumber number : std::exchange(sinceStopping_, {})) {
        if (Snip* const snip = find(number); snip && snip->state == State::Kept) {
            jobs.push_back(save(*snip, stopped_));
        }
    }
    return jobs;
}

std::optional<SaveJob> Saving::saveLast() {
    // One that is saved, or on its way, gets no second file.
    if (snips_.empty() || snips_.back().state != State::Kept) {
        return std::nullopt;
    }
    startCount(Showing::Saved, lastUsed_);
    return save(snips_.back(), lastUsed_);
}

void Saving::movedLast(const Folder& folder) {
    lastUsed_ = folder;
    if (!snips_.empty() && snips_.back().state == State::Saved) {
        snips_.back().folder = folder;
        startCount(Showing::Saved, folder);
        cardCount_ = 1;
    }
}

std::vector<SaveJob> Saving::chooseForWaiting(const Folder& folder) {
    std::vector<SaveJob> jobs;
    startCount(Showing::Saved, folder);
    for (Snip& snip : snips_) {
        if (snip.state == State::Waiting) {
            if (chosen_ == snip.folder) {
                chosen_ = folder;  // or the next snip would fail the same way
                showing_ = Showing::Series;
            }
            jobs.push_back(save(snip, folder));
        }
    }
    return jobs;
}

void Saving::saved(SnipNumber number) {
    Snip* const snip = find(number);
    if (!snip || snip->state == State::Saved) {
        return;
    }
    snip->state = State::Saved;
    if (showing_ == Showing::Failed && waiting() == 0) {
        startCount(Showing::Saved, snip->folder);
    } else if (showing_ == Showing::Nothing) {
        // A snip that had waited is safe now, which is worth a card of its own.
        startCount(Showing::Saved, snip->folder);
    }
    if (snip->folder == cardFolder_) {
        ++cardCount_;
    }
}

void Saving::failed(SnipNumber number, SaveFailure why) {
    if (Snip* const snip = find(number)) {
        const bool isNew = snip->state != State::Waiting;
        snip->state = State::Waiting;
        snip->why = why;
        if (isNew) {
            showing_ = Showing::Failed;
        }
    }
}

std::vector<SaveJob> Saving::tryAgain(const Folder& folder) const {
    std::vector<SaveJob> jobs;
    for (const Snip& snip : snips_) {
        if (snip.state == State::Waiting && snip.folder == folder) {
            jobs.push_back({.snip = snip.number, .folder = snip.folder});
        }
    }
    return jobs;
}

std::size_t Saving::waiting() const noexcept {
    return static_cast<std::size_t>(
        std::ranges::count_if(snips_, [](const Snip& snip) { return snip.state == State::Waiting; }));
}

void Saving::cardClosed() {
    showing_ = Showing::Nothing;
    cardCount_ = 0;
    sinceStopping_.clear();
}

std::optional<Card> Saving::card(bool likeWindows) const {
    Card card;
    const auto offer = [&](Button button, Text label, std::vector<std::wstring> values = {}) {
        card.offers.push_back({.button = button, .label = {.name = label, .values = std::move(values)}});
    };
    const auto offerPinAndDraw = [&] {
        if (!likeWindows) {
            offer(Button::Pin, Text::Pin);
            offer(Button::Draw, Text::Draw);
        }
    };
    const auto offerMove = [&] {
        if (!likeWindows) {
            offer(Button::Move, Text::Move);
        }
    };
    const auto sayCount = [&] {
        if (cardCount_ > 0) {
            card.lines.push_back(counted(cardCount_, Text::SavedOne, Text::SavedOther, {cardFolder_.name}));
        }
    };

    switch (showing_) {
        case Showing::Nothing: return std::nullopt;
        case Showing::Copied:
            card.lines.push_back({.name = Text::Copied, .values = {}});
            if (!likeWindows) {
                offer(Button::SaveTo, Text::SaveTo, {lastUsed_.name});
            }
            offerPinAndDraw();
            break;
        case Showing::Series:
            sayCount();
            offer(Button::StopSaving, Text::StopSaving);
            offerPinAndDraw();
            offerMove();
            break;
        case Showing::Stopped:
            card.lines.push_back({.name = Text::SavingStopped, .values = {}});
            offer(Button::Undo, Text::Undo);
            offer(Button::OpenFolder, Text::OpenFolder);
            break;
        case Showing::AfterStopping: {
            card.lines.push_back({.name = Text::CopiedSavingOff, .values = {}});
            card.offers.push_back({.button = Button::SaveTheseToo,
                                   .label = counted(sinceStopping_.size(), Text::SaveThisToo, Text::SaveTheseToo)});
            offerPinAndDraw();
            break;
        }
        case Showing::Saved:
            sayCount();
            offerPinAndDraw();
            offerMove();
            break;
        case Showing::Failed: {
            const auto last = std::ranges::find_if(snips_.rbegin(), snips_.rend(),
                                                   [](const Snip& snip) { return snip.state == State::Waiting; });
            if (last == snips_.rend()) {
                return std::nullopt;
            }
            card.lines.push_back({.name = Text::CouldNotSave, .values = {last->folder.name}});
            card.lines.push_back({.name = reason(last->why), .values = {}});
            if (last->why == SaveFailure::DriveGone) {
                card.lines.back().values.push_back(last->folder.path.substr(0, 2));
            }
            if (waiting() > 1) {
                card.lines.push_back(counted(waiting(), Text::WaitingOne, Text::WaitingOther));
            }
            offer(Button::ChooseFolder, Text::ChooseFolder);
            card.staysOpen = true;
            break;
        }
    }
    return card;
}

Saving::Snip* Saving::find(SnipNumber number) noexcept {
    const auto found = std::ranges::find(snips_, number, &Snip::number);
    return found == snips_.end() ? nullptr : &*found;
}

SaveJob Saving::save(Snip& snip, const Folder& folder) {
    snip.state = State::Writing;
    snip.folder = folder;
    lastUsed_ = folder;
    return {.snip = snip.number, .folder = folder};
}

void Saving::startCount(Showing showing, const Folder& folder) {
    showing_ = showing;
    cardFolder_ = folder;
    cardCount_ = 0;
}

// Only snips that something can still happen to are remembered.
void Saving::forgetFinished() {
    std::erase_if(snips_, [this](const Snip& snip) {
        const bool offered = std::ranges::find(sinceStopping_, snip.number) != sinceStopping_.end();
        return snip.state == State::Saved || (snip.state == State::Kept && !offered);
    });
}

}  // namespace snip
