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

void offerPinAndDraw(Card& card) {
    offer(card, Button::Pin, std::wstring(text(Text::Pin)), false);
    offer(card, Button::Draw, std::wstring(text(Text::Draw)), false);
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
        showing_ = Showing::Nothing;  // the next snip opens a new card
        return;
    }
    showing_ = Showing::Stopped;
    stopped_ = *before;
    lastBeforeStopping_ = snips_.empty() ? 0 : snips_.back().number;
}

std::optional<SaveJob> Saving::snipTaken(SnipNumber number, std::wstring note) {
    std::erase_if(own_, [](const OwnCard& own) { return own.isBack; });  // it was seen, and is still in the list
    // Only snips that something can still happen to are remembered.
    std::erase_if(snips_, [this](const Snip& snip) {
        return snip.state == State::Saved || (snip.state == State::Kept && !isSinceStopping(snip) && !hasOwnCard(snip.number));
    });
    snips_.push_back({.number = number, .state = State::Kept, .folder = {}, .note = std::move(note)});
    isCopied_ = true;
    shownBelow_ = number;
    open(chosen_);
    return chosen_ ? std::optional(save(snips_.back(), *chosen_)) : std::nullopt;
}

// The card about the newest one.
void Saving::open(std::optional<Folder> folder) {
    if (folder) {
        if (showing_ != Showing::Counting || countFolder_ != *folder) {
            startCount(*folder);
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
        shownBelow_ = gif;
        open(std::nullopt);  // the card may have been closed, and now there is something to tell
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
        shownBelow_ = gif;
        open(chosen_);
        return save(snip, *chosen_);
    }
    own_.push_back({.gif = gif, .wasFound = true});
    return std::nullopt;
}

bool Saving::isWaiting(SnipNumber snip) const noexcept {
    const auto found = std::ranges::find(snips_, snip, &Snip::number);
    return found != snips_.end() && found->state != State::Kept && found->state != State::Saved;
}

bool Saving::isFinishing(SnipNumber gif) const noexcept {
    const auto found = std::ranges::find(snips_, gif, &Snip::number);
    return found != snips_.end() && found->state == State::Unfinished;
}

bool Saving::hasOwnCard(SnipNumber number) const noexcept {
    return std::ranges::find(own_, number, &OwnCard::gif) != own_.end();
}

std::optional<SnipNumber> Saving::ownCard() const noexcept {
    const bool shows = !own_.empty() && (own_.front().isBack || (!failureOpen_ && showing_ == Showing::Nothing));
    return shows ? std::optional(own_.front().gif) : std::nullopt;
}

void Saving::ownCardCopied() {
    if (ownCard()) {
        own_.front().isCopied = true;
    }
}

void Saving::cameBack(SnipNumber snip, bool isSaved) {
    std::erase_if(own_, [snip](const OwnCard& own) { return own.isBack || own.gif == snip; });
    own_.push_front({.gif = snip, .wasFound = false, .isCopied = true, .isBack = true, .isSaved = isSaved});
    if (!failureOpen_) {
        showing_ = Showing::Nothing;  // it would come up again once this one is closed
    }
}

Saving::OwnCard* Saving::back() noexcept {
    return !own_.empty() && own_.front().isBack ? &own_.front() : nullptr;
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
    if (OwnCard* const own = back()) {
        own->isCopied = worked;
    } else {
        isCopied_ = worked;
    }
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
        shownBelow_ = jobs.back().snip;
        startCount(stopped_);
    }
    return jobs;
}

std::optional<SaveJob> Saving::saveLast() {
    if (!snips_.empty() && snips_.back().state == State::Unfinished && snips_.back().folder.path.empty()) {
        snips_.back().folder = lastUsed_;  // as soon as its file is there
        shownBelow_ = snips_.back().number;
        startCount(lastUsed_);
        return std::nullopt;
    }
    // One that is saved, or on its way, gets no second file.
    if (snips_.empty() || snips_.back().state != State::Kept) {
        return std::nullopt;
    }
    std::erase_if(own_, [this](const OwnCard& own) { return own.gif == snips_.back().number; });
    shownBelow_ = snips_.back().number;
    startCount(lastUsed_);
    return save(snips_.back(), lastUsed_);
}

std::optional<SaveJob> Saving::saveShown() {
    const auto own = ownCard();
    if (!own) {
        return saveLast();
    }
    if (OwnCard* const mine = back()) {
        mine->goesTo = lastUsed_;
    } else {
        own_.pop_front();
        shownBelow_ = *own;
        startCount(lastUsed_);
    }
    return save(findOrAdd(*own, State::Kept), lastUsed_);
}

SaveJob Saving::saveOnce(SnipNumber number) {
    Snip& snip = findOrAdd(number, State::Kept);
    // One that is on its way to a folder, or waits for it, still belongs there.
    const bool hasFolder = snip.state == State::Writing || snip.state == State::Waiting;
    snip.before = snip.state;
    const Folder folder = hasFolder ? snip.folder : lastUsed_;
    shownBelow_ = number;
    if (showing_ != Showing::Counting || countFolder_ != folder) {
        startCount(folder);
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
    if (showing_ == Showing::Counting && count_ == 0) {
        showing_ = Showing::Nothing;  // it was opened for this one, and has nothing to say
    }
}

void Saving::goOn(const SaveJob& left) {
    snips_.push_back({.number = left.snip, .state = State::Writing, .folder = left.folder});
}

void Saving::moved(SnipNumber snip, const Folder& folder) {
    lastUsed_ = folder;
    if (OwnCard* const own = back(); own && own->gif == snip) {
        own->goesTo = folder;
        own->isSaved = true;
        findOrAdd(snip, State::Saved).folder = folder;  // if that fails, it is told like any other
        return;
    }
    // Another one may have been taken while the folder was chosen, and the card is about that then.
    if (Snip* const known = find(snip); known && known->state == State::Saved && shownBelow_ == snip) {
        known->folder = folder;
        startCount(folder);
        count_ = 1;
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
    if (!jobs.empty()) {
        shownBelow_ = jobs.back().snip;
    }
    startCount(folder);
    return jobs;
}

void Saving::saved(SnipNumber number) {
    Snip* const snip = find(number);
    if (!snip || snip->state == State::Saved) {
        return;
    }
    snip->state = State::Saved;
    if (std::exchange(snip->isAgain, false)) {
        return;
    }
    if (OwnCard* const own = back(); own && own->gif == number) {
        own->isSaved = true;
        failureOpen_ = failureOpen_ && waiting() > 0;
        return;
    }
    const auto isCounted = [&] { return showing_ == Showing::Counting && countFolder_ == snip->folder; };
    // A snip that had waited is safe now, which is worth a card of its own.
    if (!isCounted() && (showing_ == Showing::Nothing || (failureOpen_ && showing_ != Showing::Stopped))) {
        shownBelow_ = number;
        startCount(snip->folder);
    }
    if (isCounted()) {
        ++count_;
    }
    failureOpen_ = failureOpen_ && waiting() > 0;
}

void Saving::failed(SnipNumber number, SaveFailure why) {
    if (Snip* const snip = find(number)) {
        // The card about that says more than its own.
        std::erase_if(own_, [number](const OwnCard& own) { return own.isBack && own.gif == number; });
        // One that fails again was told about before.
        failureOpen_ = failureOpen_ || snip->state != State::Waiting;
        snip->state = State::Waiting;
        snip->why = why;
        snip->isAgain = false;
    }
}

std::vector<SaveJob> Saving::tryAgain() const {
    std::vector<SaveJob> jobs;
    for (const Snip& snip : snips_) {
        if (snip.state == State::Waiting) {
            jobs.push_back({.snip = snip.number, .folder = snip.folder});
        }
    }
    return jobs;
}

std::size_t Saving::waiting() const noexcept {
    return static_cast<std::size_t>(std::ranges::count(snips_, State::Waiting, &Snip::state));
}

void Saving::cardClosed() {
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
    if (ownCard()) {
        return own_.front().isBack ? cardOfOneBack(own_.front()) : cardOf(own_.front());
    }
    if (failureOpen_) {
        return failureCard();
    }
    Card card;
    switch (showing_) {
        case Showing::Nothing: return std::nullopt;
        case Showing::Copied:
            write(card, std::wstring(text(isCopied_ ? Text::Copied : Text::CouldNotCopy)));
            offer(card, Button::SaveTo, text(Text::SaveTo, {lastUsed_.name}), true);
            offerPinAndDraw(card);
            break;
        case Showing::Counting:
            write(card, count_ > 0 ? countedText(count_, Text::SavedOne, Text::SavedOther, countFolder_.name) : std::wstring{});
            card.hasMark = chosen_.has_value();
            if (chosen_) {
                offer(card, Button::StopSaving, std::wstring(text(Text::StopSaving)), true);
            }
            offerPinAndDraw(card);
            offer(card, Button::Move, std::wstring(text(Text::Move)), false);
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
                offerPinAndDraw(card);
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
    offer(card, Button::SaveTo, text(Text::SaveTo, {lastUsed_.name}), true);
    offerPinAndDraw(card);
    return card;
}

Card Saving::cardOfOneBack(const OwnCard& own) const {
    Card card;
    const auto found = std::ranges::find(snips_, own.gif, &Snip::number);
    const State state = found != snips_.end() ? found->state : own.isSaved ? State::Saved : State::Kept;
    const bool isOnItsWay = own.goesTo && state == State::Writing;
    if (!isOnItsWay) {
        card.lines.push_back(own.goesTo ? countedText(1, Text::SavedOne, Text::SavedOther, own.goesTo->name)
                                        : std::wstring(text(own.isCopied ? Text::Copied : Text::CouldNotCopy)));
    }
    if (state == State::Kept && !own.isSaved) {
        offer(card, Button::SaveTo, text(Text::SaveTo, {lastUsed_.name}), true);
    }
    offerPinAndDraw(card);
    if (state == State::Saved || own.isSaved || isOnItsWay) {
        offer(card, Button::Move, std::wstring(text(Text::Move)), false);
    }
    return card;
}

Card canceledCard() {
    Card card{.lines = {std::wstring(text(Text::RecordingCanceled))}, .offers = {}};
    offer(card, Button::UndoCancel, std::wstring(text(Text::Undo)), true);
    return card;
}

Card noGifCard(Text what, std::optional<SaveFailure> why) {
    Card card{.lines = {std::wstring(text(what))}, .offers = {}};
    if (why) {
        card.lines.push_back(reasonOf(*why, {}));
    }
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

void Saving::startCount(const Folder& folder) {
    showing_ = Showing::Counting;
    countFolder_ = folder;
    count_ = 0;
}

bool Saving::isSinceStopping(const Snip& snip) const noexcept {
    return showing_ == Showing::Stopped && snip.state == State::Kept && snip.number > lastBeforeStopping_;
}

}  // namespace snip
