#include "core/Saving.h"

#include "core/FileNames.h"
#include "text/Text.h"

#include <algorithm>

namespace snip {

namespace {

using Button = Card::Button;

void offer(Card& card, Button button, std::wstring words, bool aboutSaving) {
    card.offers.push_back({.button = button, .words = std::move(words), .aboutSaving = aboutSaving});
}

void offerToSave(Card& card, const Folder& folder) {
    offer(card, Button::SaveTo, text(Text::SaveTo, {folder.name}), true);
    offer(card, Button::SaveElsewhere, std::wstring(text(Text::SaveElsewhere)), true);
}

void offerTheRest(Card& card) {
    offer(card, Button::Pin, std::wstring(text(Text::Pin)), false);
    offer(card, Button::Draw, std::wstring(text(Text::Draw)), false);
    offer(card, Button::More, std::wstring(text(Text::SeeMore)), false);
}

}  // namespace

Folder folderAt(const std::wstring& path) {
    return {.path = path, .name = folderName(path)};
}

Card changesNotSavedCard(std::optional<SaveFailure> why, bool isSnip) {
    Card card{.lines = {std::wstring(text(Text::ChangesNotSaved))}, .offers = {}, .staysOpen = true};
    if (why) {
        card.lines.push_back(reasonOf(*why, {}));
        offer(card, Button::EditAgain, std::wstring(text(Text::EditGif)), true);
    } else {
        card.lines.emplace_back(text(isSnip ? Text::SnipAsBefore : Text::GifAsBefore));
    }
    return card;
}

std::wstring reasonOf(SaveFailure why, const Folder& folder) {
    switch (why) {
        case SaveFailure::DiskFull: return std::wstring(text(Text::DiskFull));
        case SaveFailure::NoPermission: return std::wstring(text(Text::NoPermission));
        case SaveFailure::DriveGone: return text(Text::DriveGone, {folder.path.substr(0, 2)});
        case SaveFailure::NetworkGone: return std::wstring(text(Text::NetworkGone));
        case SaveFailure::FileInUse: return std::wstring(text(Text::FileInUse));
        default: return std::wstring(text(Text::FolderGone));
    }
}

void Saving::choose(std::optional<Folder> folder) {
    if (chosen_ == folder) {
        return;
    }
    const auto before = std::exchange(chosen_, std::move(folder));
    if (chosen_) {
        lastUsed_ = *chosen_;  // also if it is let go again before the next snip
        showing_ = Showing::Nothing;  // the next snip opens a new card
        return;
    }
    showing_ = Showing::Stopped;
    stopped_ = *before;
    lastBeforeStopping_ = snips_.empty() ? 0 : snips_.back().number;
}

std::optional<SaveJob> Saving::snipTaken(SnipNumber number, std::wstring note) {
    back_.reset();  // it was seen, and is still in the list
    // Only snips that something can still happen to are remembered.
    std::erase_if(snips_, [this](const Snip& snip) {
        return snip.state == State::Saved || (snip.state == State::Kept && !isSinceStopping(snip) && !hasOwnCard(snip.number));
    });
    snips_.push_back({.number = number, .state = State::Kept, .folder = {}, .note = std::move(note)});
    isCopied_ = true;
    open(number, chosen_);
    return chosen_ ? std::optional(save(snips_.back(), *chosen_)) : std::nullopt;
}

void Saving::open(SnipNumber about, const std::optional<Folder>& folder) {
    shownBelow_ = about;
    if (folder) {
        if (showing_ != Showing::Counting || countFolder_ != *folder) {
            startCount(about, *folder);
        }
    } else if (showing_ != Showing::Stopped) {
        showing_ = Showing::Copied;
    }
}

// ---- a GIF

void Saving::gifStopped(SnipNumber gif, std::wstring note) {
    const auto job = snipTaken(gif);
    Snip& snip = snips_.back();
    snip.state = State::Unfinished;
    snip.folder = job ? job->folder : Folder{};
    snip.note = std::move(note);
    isSlow_ = false;
}

std::optional<SaveJob> Saving::gifFinished(SnipNumber gif, Clipboard clipboard) {
    Snip* const snip = find(gif);
    if (!snip || snip->state != State::Unfinished) {
        return std::nullopt;
    }
    snip->state = State::Kept;
    if (!snip->folder.path.empty()) {
        const Folder last = lastUsed_;
        SaveJob job = save(*snip, snip->folder);
        if (snips_.back().number != gif) {
            lastUsed_ = last;  // a newer one has set it since
        }
        return job;
    }
    if (clipboard == Clipboard::HasNewer) {
        snip->isOnlyReady = true;
        if (showing_ == Showing::Stopped && snips_.back().number == gif) {
            return std::nullopt;  // that card offers to save it, and Undo is worth more than a new one
        }
        own_.push_back({.gif = gif, .wasFound = false});
        if (showing_ == Showing::Copied && snips_.back().number == gif) {
            showing_ = Showing::Nothing;  // its own card says what is true now
        }
    } else {
        open(gif, std::nullopt);  // the card may have been closed, and now there is something to tell
    }
    return std::nullopt;
}

void Saving::gifFailed(SnipNumber gif) {
    const bool wasNewest = !snips_.empty() && snips_.back().number == gif;
    std::erase_if(snips_, [gif](const Snip& snip) { return snip.number == gif; });
    if (wasNewest && (showing_ == Showing::Copied || (showing_ == Showing::Counting && count_ == 0))) {
        showing_ = Showing::Nothing;
    }
}

std::optional<SaveJob> Saving::gifFound(SnipNumber gif, std::wstring note) {
    Snip& snip = findOrAdd(gif, State::Kept);
    snip.note = std::move(note);
    if (chosen_) {
        open(gif, chosen_);
        return save(snip, *chosen_);
    }
    own_.push_back({.gif = gif, .wasFound = true});
    return std::nullopt;
}

bool Saving::isWaiting(SnipNumber snip) const noexcept {
    const auto found = std::ranges::find(snips_, snip, &Snip::number);
    return found != snips_.end() && found->state != State::Kept && found->state != State::Saved;
}

bool Saving::canSave(SnipNumber snip) const noexcept {
    const auto found = std::ranges::find(snips_, snip, &Snip::number);
    return found == snips_.end() || found->state == State::Kept || (found->state == State::Unfinished && found->folder.path.empty());
}

bool Saving::isFinishing(SnipNumber gif) const noexcept {
    const auto found = std::ranges::find(snips_, gif, &Snip::number);
    return found != snips_.end() && found->state == State::Unfinished;
}

bool Saving::hasOwnCard(SnipNumber number) const noexcept {
    return (back_ && back_->snip == number) || std::ranges::find(own_, number, &OwnCard::gif) != own_.end();
}

std::optional<SnipNumber> Saving::ownCard() const noexcept {
    if (back_) {
        return back_->snip;
    }
    return own_.empty() || failureOpen_ || showing_ != Showing::Nothing ? std::nullopt : std::optional(own_.front().gif);
}

void Saving::ownCardCopied() {
    if (!back_ && ownCard()) {
        own_.front().isCopied = true;
    }
}

void Saving::dropOwnCard(SnipNumber number) {
    std::erase_if(own_, [number](const OwnCard& own) { return own.gif == number; });
    if (back_ && back_->snip == number) {
        back_.reset();
    }
}

void Saving::cameBack(SnipNumber snip, bool isSaved, bool keepsOther) {
    dropOwnCard(snip);
    back_ = {.snip = snip, .isSaved = isSaved};
    if (!failureOpen_ && !keepsOther) {
        showing_ = Showing::Nothing;  // it would come up again once this one is closed
    }
}

std::optional<SnipNumber> Saving::about() const noexcept {
    if (const auto own = ownCard()) {
        return own;
    }
    if (failureOpen_) {
        const auto last = std::ranges::find(snips_.rbegin(), snips_.rend(), State::Waiting, &Snip::state);
        return last == snips_.rend() ? std::nullopt : std::optional(last->number);
    }
    return showing_ == Showing::Nothing || shownBelow_ == 0 ? std::nullopt : std::optional(shownBelow_);
}

void Saving::copied(bool worked) noexcept {
    (back_ ? back_->isCopied : isCopied_) = worked;
}

void Saving::undoStop() {
    if (showing_ == Showing::Stopped) {
        chosen_ = stopped_;
        showing_ = Showing::Nothing;
    }
}

std::vector<SaveJob> Saving::saveTheseToo() {
    std::vector<SaveJob> jobs;
    for (Snip& snip : snips_) {
        if (isSinceStopping(snip)) {
            jobs.push_back(save(snip, stopped_));
        }
    }
    if (!jobs.empty()) {
        startCount(jobs.back().snip, stopped_);
    }
    return jobs;
}

std::optional<SaveJob> Saving::saveLast() {
    return snips_.empty() ? std::nullopt : saveTo(snips_.back().number, Folder(lastUsed_));
}

std::optional<SaveJob> Saving::saveShown() {
    const auto own = ownCard();
    return own ? saveTo(*own, Folder(lastUsed_)) : saveLast();
}

std::optional<SaveJob> Saving::saveTo(SnipNumber number, const Folder& folder) {
    Snip& snip = findOrAdd(number, State::Kept);
    if (snip.state == State::Unfinished && snip.folder.path.empty()) {
        snip.folder = folder;  // as soon as its file is there
        if (back_ && back_->snip == number) {
            back_->goesTo = folder;
        } else {
            startCount(number, folder);
        }
        return std::nullopt;
    }
    // One that is saved, or on its way, gets no second file.
    if (snip.state != State::Kept) {
        return std::nullopt;
    }
    if (back_ && back_->snip == number) {
        back_->goesTo = folder;
    } else {
        dropOwnCard(number);
        startCount(number, folder);
    }
    return save(snip, folder);
}

SaveJob Saving::saveOnce(SnipNumber number) {
    const Snip& snip = findOrAdd(number, State::Kept);
    // One that is on its way to a folder, or waits for it, still belongs there.
    const bool hasFolder = snip.state == State::Writing || snip.state == State::Waiting;
    return saveOnceTo(number, Folder(hasFolder ? snip.folder : lastUsed_));
}

SaveJob Saving::saveOnceTo(SnipNumber number, const Folder& folder) {
    Snip& snip = findOrAdd(number, State::Kept);
    snip.before = snip.state;
    if (back_ && back_->snip == number) {
        back_->goesTo = folder;  // its card is there, and says what becomes of it
    } else {
        dropOwnCard(number);
        open(number, folder);
    }
    return save(snip, folder);
}

void Saving::saveAgain(SnipNumber number, const Folder& folder) {
    Snip& snip = findOrAdd(number, State::Saved);
    snip.before = snip.state;
    snip.isAgain = snip.state == State::Saved;  // one that waits was told about, so its success is too
    snip.state = State::Writing;
    snip.folder = folder;
    failureOpen_ = failureOpen_ && waiting() > 0;
}

void Saving::takenBack(SnipNumber number) {
    Snip* const snip = find(number);
    if (!snip || snip->state != State::Writing) {
        return;
    }
    snip->state = snip->before;
    snip->isAgain = false;
    if (back_ && back_->snip == number) {
        back_->goesTo.reset();
    }
    if (showing_ == Showing::Counting && count_ == 0) {
        showing_ = Showing::Nothing;  // it was opened for this one, and has nothing to say
    }
}

void Saving::goOn(const SaveJob& left) {
    snips_.push_back({.number = left.snip, .state = State::Writing, .folder = left.folder});
}

void Saving::moved(SnipNumber snip, const Folder& folder) {
    lastUsed_ = folder;
    if (back_ && back_->snip == snip) {
        back_->goesTo = folder;
        back_->isSaved = true;
        findOrAdd(snip, State::Saved).folder = folder;  // if that fails, it is told like any other
        return;
    }
    Snip* const known = find(snip);
    if (known && known->state == State::Waiting) {
        known->state = State::Writing;  // for that one now
        known->folder = folder;
        known->isTried = false;
        failureOpen_ = failureOpen_ && waiting() > 0;
        if (showing_ != Showing::Stopped) {
            startCount(snip, folder);
        }
    }
    // Another one may have been taken while the folder was chosen, and the card is about that then.
    if (known && known->state == State::Saved && shownBelow_ == snip) {
        known->folder = folder;
        startCount(snip, folder);
        count_ = 1;
    }
}

void Saving::hasNoFile(SnipNumber number) noexcept {
    if (Snip* const snip = find(number); snip && snip->state == State::Saved) {
        snip->state = State::Kept;
    }
    if (back_ && back_->snip == number) {
        back_->isSaved = false;
        back_->goesTo.reset();
    }
}

void Saving::deleted(SnipNumber number) noexcept {
    if (Snip* const snip = find(number); snip && snip->state == State::Waiting) {
        snip->state = State::Saved;  // there is nothing left to do about it
        snip->isTried = false;
        failureOpen_ = failureOpen_ && waiting() > 0;
    }
}

std::vector<SaveJob> Saving::chooseForWaiting(const Folder& folder) {
    std::vector<SaveJob> jobs;
    for (Snip& snip : snips_) {
        if (snip.state == State::Waiting) {
            if (chosen_ == snip.folder) {
                chosen_ = folder;  // or the next snip would fail the same way
            }
            jobs.push_back(save(snip, folder));
        }
    }
    failureOpen_ = false;
    if (!jobs.empty()) {  // their own folder can be back since that window was opened
        startCount(jobs.back().snip, folder);
    }
    return jobs;
}

void Saving::saved(SnipNumber number) {
    Snip* const snip = find(number);
    if (!snip || snip->state == State::Saved) {
        return;
    }
    snip->state = State::Saved;
    snip->isTried = false;
    if (std::exchange(snip->isAgain, false)) {
        return;
    }
    if (back_ && back_->snip == number) {
        back_->isSaved = true;
        failureOpen_ = failureOpen_ && waiting() > 0;
        return;
    }
    const auto isCounted = [&] { return showing_ == Showing::Counting && countFolder_ == snip->folder; };
    // A snip that had waited is safe now, which is worth a card of its own.
    if (!isCounted() && (showing_ == Showing::Nothing || (failureOpen_ && showing_ != Showing::Stopped))) {
        startCount(number, snip->folder);
    }
    if (isCounted()) {
        ++count_;
    }
    failureOpen_ = failureOpen_ && waiting() > 0;
}

void Saving::failed(SnipNumber number, SaveFailure why) {
    if (Snip* const snip = find(number)) {
        // The card about that says more than its own.
        if (back_ && back_->snip == number) {
            back_.reset();
        }
        // One that fails again was told about before.
        failureOpen_ = failureOpen_ || snip->state != State::Waiting;
        snip->state = State::Waiting;
        snip->why = why;
        snip->isAgain = false;
        snip->isTried = false;
    }
}

std::vector<Folder> Saving::waitedFor() const {
    std::vector<Folder> folders;
    std::vector<std::wstring> tried;
    for (const Snip& snip : snips_) {
        if (snip.state == State::Waiting && snip.isTried) {
            tried.push_back(snip.folder.path);
        } else if (snip.state == State::Waiting && std::ranges::find(folders, snip.folder.path, &Folder::path) == folders.end()) {
            folders.push_back(snip.folder);
        }
    }
    std::erase_if(folders, [&](const Folder& folder) { return std::ranges::find(tried, folder.path) != tried.end(); });
    return folders;
}

std::optional<SaveJob> Saving::tryAgain(const Folder& folder) {
    const auto first = std::ranges::find_if(snips_, [&](const Snip& snip) { return snip.state == State::Waiting && snip.folder.path == folder.path; });
    if (first == snips_.end() || std::exchange(first->isTried, true)) {
        return std::nullopt;
    }
    return SaveJob{.snip = first->number, .folder = first->folder};
}

std::vector<SaveJob> Saving::tryOthers(SnipNumber saved) {
    std::vector<SaveJob> jobs;
    const Snip* const there = find(saved);
    for (Snip& snip : snips_) {
        if (there && snip.state == State::Waiting && snip.folder.path == there->folder.path && !std::exchange(snip.isTried, true)) {
            jobs.push_back({.snip = snip.number, .folder = snip.folder});
        }
    }
    return jobs;
}

std::size_t Saving::waiting() const noexcept {
    return static_cast<std::size_t>(std::ranges::count(snips_, State::Waiting, &Snip::state));
}

void Saving::cardClosed() {
    if (back_) {
        back_.reset();
        return;
    }
    if (ownCard()) {
        own_.pop_front();
        return;
    }
    // If saving was stopped under a failure card, nobody has seen that yet, nor its Undo.
    if (std::exchange(failureOpen_, false) && showing_ == Showing::Stopped) {
        return;
    }
    showing_ = Showing::Nothing;
    isCopied_ = true;
}

std::optional<Card> Saving::card() const {
    if (back_) {
        return cardOf(*back_);
    }
    if (ownCard()) {
        return cardOf(own_.front());
    }
    if (failureOpen_) {
        return failureCard();
    }
    Card card;
    switch (showing_) {
        case Showing::Nothing: return std::nullopt;
        case Showing::Copied:
            write(card, std::wstring(text(isCopied_ ? Text::Copied : Text::CouldNotCopy)));
            offerToSave(card, lastUsed_);
            offerTheRest(card);
            break;
        case Showing::Counting:
            write(card, count_ > 0 ? countedText(count_, Text::SavedOne, Text::SavedOther, countFolder_.name) : std::wstring{});
            card.hasMark = chosen_.has_value();
            if (chosen_) {
                offer(card, Button::StopSaving, std::wstring(text(Text::StopSaving)), true);
            }
            offer(card, Button::Move, std::wstring(text(Text::MoveElsewhere)), false);
            offerTheRest(card);
            break;
        case Showing::Stopped: {
            const auto since = static_cast<std::size_t>(
                std::ranges::count_if(snips_, [this](const Snip& snip) { return isSinceStopping(snip); }));
            if (since == 0) {
                card.lines.emplace_back(text(Text::SavingStopped));
                offer(card, Button::Undo, std::wstring(text(Text::Undo)), true);
                offer(card, Button::OpenFolder, std::wstring(text(Text::OpenFolder)), true);
            } else {
                write(card, std::wstring(text(isCopied_ ? Text::CopiedSavingOff : Text::CouldNotCopy)));
                offer(card, Button::SaveTheseToo, countedText(since, Text::SaveThisToo, Text::SaveTheseToo), true);
                offerTheRest(card);
            }
            break;
        }
    }
    return card;
}

void Saving::write(Card& card, std::wstring words) const {
    const Snip* const newest = snips_.empty() ? nullptr : &snips_.back();
    if (newest && newest->state == State::Unfinished) {
        // Nothing is copied or saved yet, and most GIFs are ready before anyone could read this.
        words = isSlow_ ? std::wstring(text(Text::FinishingGif)) : std::wstring{};
        card.staysOpen = true;
    }
    if (newest && newest->isOnlyReady && newest->state == State::Kept) {
        words = text(Text::GifReady);
    }
    if (!words.empty()) {
        card.lines.push_back(std::move(words));
    }
    if (newest && !newest->note.empty()) {
        card.lines.push_back(newest->note);
    }
}

Card Saving::cardOf(const OwnCard& own) const {
    Card card;
    card.lines.emplace_back(text(own.isCopied ? Text::Copied : own.wasFound ? Text::RecordingFound : Text::GifReady));
    if (const auto found = std::ranges::find(snips_, own.gif, &Snip::number); found != snips_.end() && !found->note.empty()) {
        card.lines.push_back(found->note);
    }
    if (!own.isCopied) {
        offer(card, Button::Copy, std::wstring(text(Text::Copy)), true);
    }
    offerToSave(card, lastUsed_);
    offerTheRest(card);
    return card;
}

Card Saving::cardOf(const BackCard& back) const {
    Card card;
    const auto found = std::ranges::find(snips_, back.snip, &Snip::number);
    const State state = found != snips_.end() ? found->state : back.isSaved ? State::Saved : State::Kept;
    const bool isOnItsWay = back.goesTo && (state == State::Writing || state == State::Unfinished);
    if (state == State::Unfinished) {
        card.lines.emplace_back(text(Text::FinishingGif));  // nothing is copied yet either
    } else if (!isOnItsWay) {
        card.lines.push_back(back.goesTo ? countedText(1, Text::SavedOne, Text::SavedOther, back.goesTo->name)
                                         : std::wstring(text(back.isCopied ? Text::Copied : Text::CouldNotCopy)));
    }
    if (state == State::Kept && !back.isSaved) {
        offerToSave(card, lastUsed_);
    }
    if (state == State::Saved || back.isSaved || isOnItsWay) {
        offer(card, Button::Move, std::wstring(text(Text::MoveElsewhere)), false);
    }
    offerTheRest(card);
    return card;
}

Card canceledCard() {
    Card card{.lines = {std::wstring(text(Text::RecordingCanceled))}, .offers = {}};
    offer(card, Button::UndoCancel, std::wstring(text(Text::Undo)), true);
    return card;
}

Card noticeCard(Text what, std::optional<SaveFailure> why) {
    Card card{.lines = {std::wstring(text(what))}, .offers = {}};
    if (why) {
        card.lines.push_back(reasonOf(*why, {}));
    }
    return card;
}

Card welcomeCard(const std::wstring& keys) {
    // It stays until it is closed, or a snip is taken. Whoever has just installed the app may be busy with setup.
    Card card{.lines = {text(Text::WelcomeKeys, {keys}), std::wstring(text(Text::WelcomeMore))}, .staysOpen = true, .isFromApp = true};
    offer(card, Button::TakeSnip, std::wstring(text(Text::TakeASnip)), false);
    offer(card, Button::Settings, std::wstring(text(Text::Settings)), false);
    return card;
}

Card Saving::failureCard() const {
    // It is only open while a snip waits.
    const Snip& last = *std::ranges::find(snips_.rbegin(), snips_.rend(), State::Waiting, &Snip::state);
    Card card{.lines = {text(Text::CouldNotSave, {last.folder.name}), reasonOf(last.why, last.folder)}, .staysOpen = true};
    if (waiting() > 1) {
        card.lines.push_back(countedText(waiting(), Text::WaitingOne, Text::WaitingOther));
    }
    offer(card, Button::ChooseFolder, std::wstring(text(Text::ChooseFolder)), true);
    return card;
}

Saving::Snip* Saving::find(SnipNumber number) noexcept {
    const auto found = std::ranges::find(snips_, number, &Snip::number);
    return found == snips_.end() ? nullptr : &*found;
}

Saving::Snip& Saving::findOrAdd(SnipNumber number, State state) {
    if (Snip* const known = find(number)) {
        return *known;
    }
    const auto place = std::ranges::upper_bound(snips_, number, {}, &Snip::number);
    return *snips_.insert(place, {.number = number, .state = state, .folder = {}});
}

SaveJob Saving::save(Snip& snip, const Folder& folder) {
    snip.state = State::Writing;
    snip.folder = folder;
    lastUsed_ = folder;
    failureOpen_ = failureOpen_ && waiting() > 0;  // the card about it needs one that waits
    return {.snip = snip.number, .folder = folder};
}

void Saving::startCount(SnipNumber about, const Folder& folder) {
    shownBelow_ = about;
    showing_ = Showing::Counting;
    countFolder_ = folder;
    count_ = 0;
}

bool Saving::isSinceStopping(const Snip& snip) const noexcept {
    return showing_ == Showing::Stopped && snip.state == State::Kept && snip.number > lastBeforeStopping_;
}

}  // namespace snip
