#include "app/App.h"

#include "app/PictureFormats.h"
#include "app/Shell.h"
#include "clipboard/MemoryBoard.h"
#include "core/FileNames.h"
#include "core/KeptRecordings.h"
#include "core/OwnFiles.h"
#include "files/GivenCopies.h"
#include "files/Png.h"
#include "recorder/gif/GifFrames.h"
#include "text/Text.h"
#include "win/EvenIfItFails.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iterator>
#include <system_error>
#include <utility>

namespace snip::app {

using Button = Card::Button;
using What = link::Message::What;

namespace {

std::shared_ptr<const Image> pictureIn(const std::wstring& file) {
    const auto bytes = files::readWhole(file);
    auto picture = bytes ? files::fromPng(*bytes) : std::nullopt;
    return picture ? std::make_shared<const Image>(std::move(*picture)) : nullptr;
}

// Null if it can't be read, as when somebody has changed it.
std::shared_ptr<const Image> firstPictureIn(const std::wstring& gif) {
    try {
        recorder::gif::GifFrames frames(gif);
        return std::make_shared<const Image>(frames.picture(0));
    } catch (const std::exception&) {
        return nullptr;
    }
}

// For Narrator
std::wstring gifWords(recorder::Hundredths length) {
    const auto seconds = std::max<long long>(1, std::chrono::round<std::chrono::seconds>(length).count());
    return seconds == 1 ? std::wstring(text(Text::GifPictureOne)) : text(Text::GifPictureOther, {std::to_wstring(seconds)});
}

// Asking a server or a stick could take long, or wake a disk that sleeps.
bool isOnThisPc(const std::wstring& path) {
    return path.size() > 2 && path[1] == L':' && GetDriveTypeW(path.substr(0, 2).append(L"\\").c_str()) == DRIVE_FIXED;
}

// As long as a menu of the card is open. Or its buttons would go as soon as the pointer is on the menu.
class Held {
public:
    explicit Held(ui::PreviewWindow& card) : card_(card) { card_.hold(true); }
    ~Held() {
        evenIfItFails([this] { card_.hold(false); });
    }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;

private:
    ui::PreviewWindow& card_;
};

// As Windows compares names of files. Empty ones are no place.
bool isSamePlace(const std::wstring& one, const std::wstring& other) {
    return !one.empty() && CompareStringOrdinal(one.c_str(), -1, other.c_str(), -1, TRUE) == CSTR_EQUAL;
}

std::wstring nameOf(const std::wstring& path) { return std::filesystem::path(path).filename().wstring(); }

std::wstring timeWords(const WallTime& time) {
    // Windows only looks at the hour and the minute, but wants a day that there is.
    const SYSTEMTIME local{.wYear = static_cast<WORD>(time.year),
                           .wMonth = static_cast<WORD>(time.month),
                           .wDay = static_cast<WORD>(time.day),
                           .wHour = static_cast<WORD>(time.hour),
                           .wMinute = static_cast<WORD>(time.minute)};
    wchar_t words[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, words, static_cast<int>(std::size(words)));
    return words;
}

// And nothing besides, such as where it was saved.
bool saysCopied(const std::optional<Card>& card) {
    return card && card->lines == std::vector{std::wstring(text(Text::Copied))};
}

}  // namespace

App::App(Places places, Doors doors)
    : places_(std::move(places)),
      doors_(std::move(doors)),
      store_(places_.registry),
      settings_(store_.load()),
      folders_(store_.loadFolders()),
      saving_(folders_.lastUsed.empty() ? places_.usualFolder : folderAt(folders_.lastUsed)),
      preview_({.pressed = [this](Button button) { pressed(button); },
                .clicked =
                    [this] {
                        if (onCard()) {
                            pressed(Button::Draw);
                        }
                    },
                .draggedOut = [this] { dragOut(); },
                .menuWanted = [this](POINT at) { openMenu(at); },
                .closed = [this] { cardClosed(); },
                .playWanted =
                    [this] {
                        if (cardGif_) {
                            cardGif_->setPaused(false);
                            preview_.setGif(gifWords(cardGif_->length()), false);
                        }
                    }},
               {.unseen = places_.isTest}),
      pins_({.openMenu = [this](SnipNumber snip, POINT at) { openPinMenu(snip, at); },
             .press = [this](SnipNumber snip, std::uint8_t key, bool isShift) { return pressOnPin(snip, key, isShift); },
             .later = [this](std::function<void()> work) { inbox_.add(std::move(work)); },
             .closed =
                 [this] {
                     releaseUnneeded();
                     dropUnneeded();
                 }},
            places_.isTest) {
    if (!places_.isTest) {
        tray_ = std::make_unique<TrayIcon>(
            [this] {
                TrayState state = trayState();
                state.recent = recentLines();
                return trayMenu(state);
            },
            [this](const TrayItem& item) { trayChosen(item); });
    }
    clipboard_ = doors_.makeClipboard(
        [this](SnipNumber snip, bool worked) { inbox_.add([this, snip, worked] { copied(snip, worked); }); });
    clipboard_->whenLost([this] {
        inbox_.add([this] {
            dropUnneeded();
            dropWhatWasHidden();
        });
    });
    files_ = std::make_unique<files::SnipFiles>(places_.ownFolder, fileEvents(), places_.write, places_.usualFolder.path, packAs);
    next_ = files_->firstFreeNumber();
    const auto know = [this](SnipNumber snip, const auto& old) -> Known& {
        const bool isGif = old.recording != 0;
        return known_[snip] = {.recording = old.recording,
                               .taken = isGif ? 0 : old.taken,
                               .stem = old.stem,
                               .ownFile = old.ownFile,
                               .unchangedFile = old.ownFile,
                               .versions = old.versions,
                               .place = old.place,
                               .stopped = {.fileTime = old.taken, .wall = {}}};
    };
    for (const RecentSnip& old : files_->recentFromBefore()) {
        Known& known = know(old.number, old);
        known.saved = old.saved;
        known.isReleased = old.recording != 0;
    }
    // What was still waiting when the app ended, or crashed, is tried again at once.
    for (const auto& left : files_->leftFromBefore()) {
        (void)know(left.snip, left);
        saving_.goOn({.snip = left.snip, .folder = left.folder});
        files_->save({.snip = left.snip, .folder = left.folder});
    }
    if (const auto newest = recent(); !newest.empty()) {
        shown_ = newest_ = newest.front();  // so that it can still be pinned
        const Rect& place = known_[shown_].place;
        areaBefore_ = place.empty() ? std::nullopt : std::optional(place);
    }
    if (!folders_.chosen.empty()) {
        saving_.choose(folderAt(folders_.chosen));
    }
    cleanedUp_ = files::Moment::now().fileTime;
    files_->cleanUp(!settings_.keepSnipsForADay, {});
    givenEnds_.set(std::chrono::hours(1));
    showLook();
    link_ = std::make_unique<link::Link>(
        link::Role::App, [this](const link::Message& message, HWND from) { return heard(message, from); }, places_.apart);
    refreshTray();
    doors_.showInExplorer(settings_.explorerMenu);
    doors_.useShortcuts(settings_);
}

App::~App() { looking_.giveUp(); }

void App::run() {
    while (step(INFINITE)) {
    }
    settle(std::chrono::seconds(2));
}

bool App::step(DWORD longestWaitMs) {
    if (isClosed_) {
        return false;
    }
    // Everything comes as a message. In the loops of Windows' own windows this one stands still, so nothing
    // may hang on it.
    MsgWaitForMultipleObjectsEx(0, nullptr, longestWaitMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    MSG message;
    while (!isClosed_ && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            isClosed_ = true;
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return !isClosed_;
}

void App::finish() {
    isClosed_ = true;
    // Whatever isn't on our own disk yet, or only promised to the clipboard.
    constexpr std::chrono::milliseconds Longest{2000};
    const auto end = std::chrono::steady_clock::now() + Longest;
    settle(Longest);
    files_->finish(std::max(std::chrono::milliseconds(200), std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now())));
    clipboard_ = std::make_unique<clipboard::MemoryBoard>();  // the real one makes good on its promises as it goes
}

void App::letGo() {
    link_.reset();  // so that nobody talks to this one any more
    tray_.reset();
    pins_.end();
    cardGif_.reset();
    preview_.setSnipping(true);  // off the screen at once
}

// ---- a snip and a GIF

void App::begin(SnipNumber snip) {
    dropNotice();
    endFirstSnip();
    said_.reset();
    toBringBack_.reset();
    notCopied_.reset();
    shown_ = newest_ = snip;
}

void App::playSound() const {
    if (settings_.sound) {
        doors_.play();
    }
}

SnipNumber App::snipTaken(std::shared_ptr<const Image> picture, const Rect& where, bool isForbidden, bool isByTouch) {
    const SnipNumber snip = next_++;
    begin(snip);
    hints_.snipTaken(now());
    const files::Moment taken = files::Moment::now();
    const std::wstring stem = names_.next(FileKind::Snip, taken.wall);
    known_[snip] = {.taken = taken.fileTime, .stem = stem, .place = where, .isByTouch = isByTouch, .picture = picture};
    const bool isNew = newSnips_.isWanted();
    known_[snip].isAside = isNew;  // from the start, or its card would be there for a moment
    const auto job = saving_.snipTaken(snip, isForbidden ? std::wstring(text(Text::ForbiddenWindow)) : std::wstring{});
    // After a finger or a pen its buttons are there from the start.
    if (!isByTouch && saysCopied(saving_.card()) && hints_.wants(Hint::FirstSnip, settings_)) {
        firstSnip_ = {.snip = snip, .since = now()};
    }
    // The person sees it first. Everything else happens elsewhere meanwhile, or right after.
    refreshCard();
    playSound();
    copy(snip, picture);
    smallPictures_.make(snip, [picture] { return picture; });
    files_->add(snip, std::move(picture), stem, taken,
                job ? std::optional(job->folder) : std::nullopt);
    if (isNew) {
        landNew(snip);
    }
    update();
    cleanUpDaily(taken.fileTime);
    return snip;
}

// The app may run for weeks. This way it needs no clock of its own.
void App::cleanUpDaily(std::uint64_t now) {
    files_->dropOldGiven();
    if (now - cleanedUp_ < files::Day) {
        return;
    }
    cleanedUp_ = now;
    std::vector<std::wstring> needed{clipboard_->file()};
    for (const auto& [snip, known] : known_) {
        if (needsOwnCopy(snip, known)) {
            needed.push_back(known.ownFile);
        }
    }
    files_->cleanUp(false, std::move(needed));
}

// Our own copy of a snip goes as soon as neither a card nor a pin, the clipboard or a window for
// drawing needs it. That is so with "Keep copied snips for a day" turned off, and always for one
// that the person has deleted: there may be something in it that nobody else should see. Of a file that was opened
// there is no need for another one either.
void App::dropUnneeded() {
    // While there is a card, all of them can stay a little longer.
    const bool dropsAll = !settings_.keepSnipsForADay && !saving_.card();
    bool hasDropped = false;
    for (auto& [snip, known] : known_) {
        if (!known.ownFile.empty() && (dropsAll || known.isDeleted || known.isOpened) && !needsOwnCopy(snip, known)) {
            forgetOwnCopies(snip, known);
            hasDropped = true;
        }
    }
    if (hasDropped) {
        rememberRecent();
    }
}

bool App::needsOwnCopy(SnipNumber snip, const Known& known) const {
    return known.isDrawn || known.editor || pins_.find(snip) || clipboard_->holds() == snip || saving_.isWaiting(snip) ||
           saving_.hasOwnCard(snip) || snip == picksFor_;
}

void App::forgetOwnCopies(SnipNumber snip, Known& known) {
    files_->dropOwn(snip, std::exchange(known.versions, {}), known.isDeleted);
    known.ownFile.clear();
    known.unchangedFile.clear();
}

void App::settle(std::chrono::milliseconds longest) {
    files_->settle(longest);
    inbox_.empty();  // so that the list of recent snips has everything
    for (auto& [snip, known] : known_) {
        if (known.isDeleted && !known.ownFile.empty()) {
            forgetOwnCopies(snip, known);
        }
    }
}

SnipNumber App::addGif(std::uint64_t recording, std::shared_ptr<const Image> still, const Rect& where) {
    const SnipNumber snip = next_++;
    const files::Moment now = files::Moment::now();
    known_[snip] = {.recording = recording,
                    .stem = names_.next(FileKind::Gif, now.wall),
                    .place = where,
                    .picture = std::move(still),
                    .stopped = now,
                    .changesAtStop = clipboard_->changes()};
    return snip;
}

SnipNumber App::gifStopped(std::uint64_t recording, std::shared_ptr<const Image> still, const Rect& where, std::wstring note) {
    const SnipNumber snip = addGif(recording, std::move(still), where);
    begin(snip);
    saving_.gifStopped(snip, std::move(note));
    takesLong_.set(std::chrono::seconds(1));
    update();
    return snip;
}

void App::gifFinished(std::uint64_t recording, const std::wstring& file) {
    const auto snip = find(recording, false);
    if (!snip) {
        return;
    }
    Known& known = known_[*snip];
    // Never in the way of anything that was copied since, here or in another program.
    known.mustCopy = clipboard_->changes() == known.changesAtStop;
    const auto job = saving_.gifFinished(*snip, known.mustCopy ? Saving::Clipboard::Copied : Saving::Clipboard::HasNewer);
    files_->addFile(*snip, recording, file, known.stem, known.stopped, job ? std::optional(job->folder) : std::nullopt);
    if (*snip == shown_) {
        takesLong_.stop();
    }
    playSound();
    update();
}

void App::gifFailed(std::uint64_t recording, const Card& card) {
    Notice notice{.card = card, .picture = {}, .where = {}};
    if (const auto snip = find(recording, false)) {
        notice.where = known_[*snip].place;
        notice.card.staysOpen = true;  // it was recorded, and now it is lost
        saving_.gifFailed(*snip);
        known_.erase(*snip);
        if (*snip == shown_) {
            takesLong_.stop();
        }
    }
    show(std::move(notice));
}

void App::recordingCanceled(std::uint64_t recording, std::shared_ptr<const Image> still, const Rect& where) {
    show({.card = canceledCard(), .canceled = recording, .picture = std::move(still), .where = where});
}

void App::gifFound(std::uint64_t recording, const std::wstring& file, std::shared_ptr<const Image> still, std::wstring note) {
    const SnipNumber snip = addGif(recording, std::move(still), {});
    const auto job = saving_.gifFound(snip, std::move(note));
    if (job) {
        shown_ = newest_ = snip;
    }
    const Known& known = known_[snip];
    files_->addFile(snip, recording, file, known.stem, known.stopped, job ? std::optional(job->folder) : std::nullopt);
    playSound();
    update();
}

void App::show(Notice notice) {
    dropNotice();
    notice_ = std::move(notice);
    update();
}

void App::dropNotice() {
    if (const auto notice = std::exchange(notice_, std::nullopt); notice && notice->canceled != 0) {
        doors_.recorder.forgetCanceled(notice->canceled);
    }
}

// An editor's pictures lie on the disk for as long as somebody could still open it. That is so with a
// card and a pin, and as long as the GIF can be brought back from the recent ones, if there is room.
void App::releaseUnneeded() {
    const bool hasCard = troubles_.empty() && !notice_ && saving_.card();
    // Only these can come back, and a tiny recording holds files open like any other.
    std::vector<SnipNumber> newest = recent();
    newest.resize(std::min(newest.size(), RecentRemembered));
    const auto letGo = [this](Known& known) {
        known.isReleased = true;
        doors_.recorder.release(known.recording);
    };
    std::vector<KeptRecording> onlyRecent;
    for (auto& [snip, known] : known_) {
        const bool isNeeded = known.recording == 0 || known.isReleased || saving_.isFinishing(snip) || saving_.hasOwnCard(snip) ||
                              (hasCard && snip == shown_) || pins_.find(snip);
        if (isNeeded) {
            continue;
        }
        const bool canComeBack = std::ranges::find(newest, snip) != newest.end();
        // Without our own copies only what the person has saved is kept.
        if (canComeBack && (settings_.keepSnipsForADay || !known.saved.place.empty())) {
            onlyRecent.push_back({.snip = snip, .moment = momentOf(known), .bytes = doors_.recorder.bytesOf(known.recording)});
        } else {
            letGo(known);
        }
    }
    looksAgain_.stop();
    const std::size_t all = onlyRecent.size();
    const auto gone = all == 0 ? std::vector<SnipNumber>{} : toLetGo(std::move(onlyRecent), doors_.recorder.freeBytes());
    for (const SnipNumber snip : gone) {
        letGo(known_[snip]);
    }
    if (gone.size() < all) {
        // The day passes, and others fill the disk, also while nobody does anything here. Without any
        // that are kept nothing wakes the app.
        looksAgain_.set(std::chrono::minutes(10));
    }
}

// With the recorded pictures if they are there, or else as it is. Whether that can be read is known
// from the picture that its card or its pin has of it.
bool App::canEdit(SnipNumber snip) const {
    const auto found = known_.find(snip);
    if (found == known_.end() || found->second.recording == 0) {
        return false;
    }
    const Known& known = found->second;
    const bool canBeRead = (known.picture || pins_.find(snip)) && !known.unchangedFile.empty() && !saving_.isFinishing(snip);
    return doors_.recorder.canEdit(known.recording) || canBeRead;
}

void App::edit(SnipNumber snip) {
    const Known& known = known_[snip];
    if (known.change) {
        toEdit_ = snip;  // an editor has just saved it, and the next one has to go on from there
        return;
    }
    toEdit_.reset();
    if (doors_.recorder.canEdit(known.recording)) {
        doors_.recorder.openEditor(known.recording, known.saved);
    } else if (canEdit(snip)) {
        doors_.recorder.openFile(known.recording, {.file = known.unchangedFile, .saved = known.saved});
    }
}

// Whatever else wants one reads it from the file.
void App::dropPictures() {
    for (auto& [snip, known] : known_) {
        if (snip != shown_ && snip != newest_ && !saving_.isFinishing(snip) && !saving_.hasOwnCard(snip)) {
            known.picture.reset();
        }
    }
}

// ---- what became of it. All of these come from other threads, through the inbox

files::SnipFiles::Events App::fileEvents() {
    using Version = files::SnipFiles::Version;
    return {.kept =
                [this](SnipNumber snip, const std::wstring& file, Version version) {
                    inbox_.add([this, snip, file, version] { kept(snip, file, version); });
                },
            .notKept =
                [this](SnipNumber snip, SaveFailure) {
                    inbox_.add([this, snip] {
                        toDraw_.reset();
                        clipboard_->noFile(snip);
                        known_[snip].isNotKept = true;
                        if (toGive_ && toGive_->snip == snip) {
                            couldNotGive(std::exchange(toGive_, std::nullopt)->to);
                        }
                        noWindowFor(snip);
                    });
                },
            .saved =
                [this](SnipNumber snip, const SavedFile& where, const std::wstring& ownFile) {
                    inbox_.add([this, snip, where, ownFile] { saved(snip, where, ownFile); });
                },
            .failed = [this](SnipNumber snip, SaveFailure why) { inbox_.add([this, snip, why] { failed(snip, why); }); },
            .refused =
                [this](SnipNumber snip, SaveFailure why, Version version) {
                    inbox_.add([this, snip, why, version] { refused(snip, why, version); });
                }};
}

void App::kept(SnipNumber snip, const std::wstring& ownFile, files::SnipFiles::Version version) {
    using Version = files::SnipFiles::Version;
    Known& known = known_[snip];
    known.ownFile = ownFile;
    known.isNotKept = false;
    known.versions.push_back(ownFile);
    if (version != Version::Copied) {
        known.unchangedFile = ownFile;
        known.isChangeHere = known.editor != nullptr;
        if (const auto change = std::exchange(known.change, std::nullopt)) {
            if (change->keepEdited) {
                change->keepEdited();
            }
            known.hides = change->hides;
            if (known.recording != 0 && !known.hides) {
                doors_.recorder.setHides(known.recording, false);
            }
        }
    }
    if (toBringBack_ == snip) {
        toBringBack_.reset();
        known.unchangedFile = ownFile;
        known.picture.reset();  // the saved one can be another version
        bringBack(snip);
        return;
    }
    if (toOpen_.erase(snip) > 0) {
        openKept(snip);
        return;
    }
    const bool isSnip = known.recording == 0;
    const auto picture = isSnip && version != Version::Taken ? pictureIn(ownFile) : nullptr;
    if (picture) {
        showChanged(snip, picture);
    }
    if (!isSnip) {
        pins_.play(snip, ownFile);
        // After an edit it can begin with another picture. After a while nobody has kept one at all.
        if (const auto first = version != Version::Taken || !known.picture ? firstPictureIn(ownFile) : nullptr) {
            known.picture = first;
        }
        smallPictures_.make(snip, [still = known.picture] { return still; });
        if (snip == shown_) {
            refreshCard();
        }
    }
    // A new version takes the place of the old one on the clipboard, but never that of anything newer.
    // Without an editor that waits for it, somebody wanted it back and then took another one.
    const bool isForPin = version == Version::Copied && isNextForPin(known);
    const bool wasAsked = version == Version::Copied && known.editor && !isForPin;
    const bool goesThere = wasAsked || std::exchange(known.mustCopy, false) || clipboard_->holds() == snip;
    if (isSnip && version == Version::Taken) {
        clipboard_->fileReady(snip, ownFile);  // the picture is there already
    } else if (goesThere) {
        const CopyFor whom = wasAsked ? CopyFor::Editor : CopyFor::Person;
        if (picture) {
            copy(snip, picture, whom);
            clipboard_->fileReady(snip, ownFile);
        } else {
            copyFile(snip, ownFile, whom);
        }
    }
    if (isForPin) {
        pin(snip);
        answer(known, {.what = pins_.find(snip) ? What::SnipPinned : What::SnipNotPinned});
    }
    if (toDraw_ == snip) {
        draw(snip);
    }
    if (toEdit_ == snip) {
        edit(snip);
    }
    if (toGive_ && toGive_->snip == snip) {
        give(*std::exchange(toGive_, std::nullopt));
    }
    rememberRecent();
    dropPictures();
}

// The snip was drawn on, and it looks like that wherever it shows.
void App::showChanged(SnipNumber snip, const std::shared_ptr<const Image>& picture) {
    smallPictures_.make(snip, [picture] { return picture; });
    known_[snip].picture = picture;
    if (snip == shown_) {
        refreshCard();
    }
    pins_.setPicture(snip, picture);
}

void App::saved(SnipNumber snip, const SavedFile& where, const std::wstring& ownFile) {
    for (auto& [other, its] : known_) {
        if (other != snip && isSamePlace(its.saved.place, where.place)) {
            // The person has put this one in its place. Or deleting the other would delete this file.
            its.saved = {};
            files_->forgetSaved(other);
        }
    }
    Known& known = known_[snip];
    known.saved = where;
    if (known.movesTo == folderOf(where.place)) {  // or it was moved once more meanwhile
        known.movesTo.clear();
    }
    known.isDeleted = false;  // it was drawn on and saved once more
    if (!ownFile.empty()) {
        known.unchangedFile = ownFile;
    }
    saving_.saved(snip);
    save(saving_.tryOthers(snip));  // its folder can be reached
    said_.reset();
    if (std::exchange(known.isChangeHere, false)) {
        answer(known, {.what = What::GifSaved});
    }
    update();
    rememberRecent();
    dropOldVersions(known);
    if (known.hides) {
        doors_.recorder.setHides(known.recording, true);
    }
}

// Something may have been blurred since, so what it was before isn't kept for a day.
void App::dropOldVersions(Known& known) {
    const auto isInUse = [&](const std::wstring& file) {
        return file == known.ownFile || file == known.unchangedFile || file == clipboard_->file();
    };
    const auto old = std::ranges::stable_partition(known.versions, isInUse);
    if (!old.empty()) {
        files_->dropVersions({old.begin(), old.end()});
        known.versions.erase(old.begin(), old.end());
    }
}

// The clipboard or an open editor can still have needed something from before a blur when the GIF was
// saved. This is for when they don't any more.
void App::dropWhatWasHidden() {
    for (auto& [snip, known] : known_) {
        if (!known.hides || known.isAside || saving_.isWaiting(snip) || !copying_.empty()) {
            continue;
        }
        if (known.ownFile != known.unchangedFile && known.ownFile != clipboard_->file()) {
            showUnchanged(snip, known);  // the other one was only copied, and nobody knows what it shows
        }
        dropOldVersions(known);
    }
}

void App::failed(SnipNumber snip, SaveFailure why) {
    if (!saving_.showsFailure()) {
        playSound();  // once for all that wait
    }
    saving_.failed(snip, why);
    Known& known = known_[snip];
    known.movesTo.clear();
    if (known.isChangeHere) {
        answer(known, {.what = What::GifNotSaved, .why = why});
    }
    update();
}

void App::refused(SnipNumber snip, SaveFailure why, files::SnipFiles::Version version) {
    const bool isCopy = version == files::SnipFiles::Version::Copied;
    if (!isCopy) {
        saving_.takenBack(snip);
        known_[snip].change.reset();
    }
    if (toBringBack_ == snip) {
        // It was changed or taken away since the menu opened, or its folder can't be reached.
        toBringBack_.reset();
        show({.card = noticeCard(known_[snip].recording != 0 ? Text::CouldNotCopyGif : Text::CouldNotCopySnip, std::nullopt),
              .picture = {},
              .where = {}});
        return;
    }
    if (toOpen_.erase(snip) > 0) {
        noWindowFor(snip);
        return;
    }
    if (isCopy && isNextForPin(known_[snip])) {
        answer(known_[snip], {.what = What::SnipNotPinned, .why = why, .isLost = true});
    } else {
        answer(known_[snip], {.what = What::GifNotSaved, .why = why, .isCopy = isCopy, .isLost = true});
    }
    if (toEdit_ == snip) {
        edit(snip);  // from the version before
    }
    update();
}

void App::copy(SnipNumber snip, const std::shared_ptr<const Image>& picture, CopyFor whom) {
    copying_.push_back(whom);
    clipboard_->copy(snip, picture);
}

void App::copyFile(SnipNumber snip, const std::wstring& file, CopyFor whom) {
    copying_.push_back(whom);
    clipboard_->copyFile(snip, file);
}

void App::copied(SnipNumber snip, bool worked) {
    const CopyFor whom = copying_.empty() ? CopyFor::Person : copying_.front();
    if (!copying_.empty()) {
        copying_.pop_front();
    }
    if (whom == CopyFor::Editor) {
        answer(known_[snip], worked ? link::Message{.what = What::GifCopied} : link::Message{.what = What::GifNotSaved, .isCopy = true});
    }
    if (!worked && (snip == shown_ || snip == newest_)) {
        notCopied_ = snip;
        saving_.copied(false);
        update();
    }
    dropUnneeded();  // the one before isn't on the clipboard any more
    dropWhatWasHidden();
}

void App::copyWords(SnipNumber snip) {
    const auto picture = pictureOf(snip);
    if (!picture) {
        return;
    }
    const auto isStillWanted = [this, snip, next = next_, changes = clipboard_->changes()] {
        // Nothing newer may go, from here or from another program. That a snip gets its file also
        // counts as a change, but then it is still there.
        return next_ == next && (clipboard_->changes() == changes || clipboard_->holds() == snip);
    };
    reading_.add([this, snip, picture, isStillWanted] {
        std::wstring words;
        try {
            words = doors_.textIn(*picture);
        } catch (...) {
            words.clear();  // Windows couldn't, which is the same for the person
        }
        inbox_.add([this, snip, isStillWanted, words = std::move(words)] {
            if (!isStillWanted()) {
                return;
            }
            const Text result = words.empty() ? Text::NoTextFound : Text::TextCopied;
            if (!words.empty()) {
                copyText(words);
            }
            if (onCard() == snip) {
                said_ = Said{.snip = snip, .words = result};
                refreshCard();
            } else if (!card()) {
                show({.card = noticeCard(result, std::nullopt), .picture = pictureOf(snip), .where = known_[snip].place});
            }
        });
    });
}

void App::copyText(std::wstring words) {
    clipboard_->copyText(std::move(words), [this](bool worked) {
        inbox_.add([this, worked] {
            if (!worked) {
                show({.card = noticeCard(Text::CouldNotCopy, std::nullopt), .picture = {}, .where = {}});
            }
        });
    });
}

void App::copyAgain(SnipNumber snip, CopyFor whom) {
    Known& known = known_[snip];
    const auto picture = known.recording == 0 ? pictureOf(snip) : nullptr;
    if (picture) {
        copy(snip, picture, whom);
        if (!known.ownFile.empty()) {
            clipboard_->fileReady(snip, known.ownFile);  // or it comes with kept()
        }
    } else if (!known.ownFile.empty()) {
        copyFile(snip, known.ownFile, whom);
    } else {
        known.mustCopy = true;  // its file comes in a moment
        known.changesAtStop = clipboard_->changes();  // and nothing that was copied before this wish is newer
    }
}

// ---- the recent ones

std::uint64_t App::momentOf(const Known& known) noexcept { return known.recording != 0 ? known.stopped.fileTime : known.taken; }

bool App::isRecent(SnipNumber snip, const Known& known, std::uint64_t now) const {
    const bool hasFile = !known.ownFile.empty() || !known.saved.place.empty();
    return hasFile && !known.isDeleted && !known.isOpened && momentOf(known) + files::Day > now && !saving_.isFinishing(snip);
}

std::vector<SnipNumber> App::recent() const {
    const std::uint64_t now = files::Moment::now().fileTime;
    std::vector<std::pair<std::uint64_t, SnipNumber>> all;
    for (const auto& [snip, known] : known_) {
        if (isRecent(snip, known, now)) {
            all.emplace_back(momentOf(known), snip);
        }
    }
    std::ranges::sort(all, std::greater{});
    std::vector<SnipNumber> newest;
    newest.reserve(all.size());
    for (const auto& [moment, snip] : all) {
        newest.push_back(snip);
    }
    return newest;
}

std::vector<RecentLine> App::recentLines() {
    std::vector<SnipNumber> there;
    for (const SnipNumber snip : recent()) {
        const Known& known = known_[snip];
        const bool hasOwn = files::stampOf(known.ownFile) != 0;
        const bool isHere = isOnThisPc(known.saved.place);
        // What lies elsewhere is only looked for if it is chosen.
        if (!hasOwn && (known.saved.place.empty() || (isHere && files::stampOf(known.saved.place) != known.saved.stamp))) {
            continue;
        }
        there.push_back(snip);
        if (!smallPictures_.has(snip) && (hasOwn || isHere)) {
            smallPictures_.make(snip, [file = hasOwn ? known.ownFile : known.saved.place, isGif = known.recording != 0] {
                return isGif ? firstPictureIn(file) : pictureIn(file);
            });
        }
        if (there.size() == RecentInMenu) {
            break;
        }
    }
    // Only right after the app was started are any of them still to be read.
    constexpr std::chrono::milliseconds Longest{200};
    smallPictures_.wait(Longest);
    const auto today = files::Moment::now().wall.day;
    std::vector<RecentLine> lines;
    for (const SnipNumber snip : there) {
        const WallTime taken = files::Moment::at(momentOf(known_[snip])).wall;
        lines.push_back({.snip = snip,
                         .words = recentWords(known_[snip].recording != 0, taken.day != today, timeWords(taken)),
                         .picture = smallPictures_.find(snip)});
    }
    return lines;
}

void App::rememberRecent() {
    std::vector<RecentSnip> all;
    for (const SnipNumber snip : recent()) {
        const Known& known = known_[snip];
        all.push_back({.recording = known.recording,
                       .taken = momentOf(known),
                       .stem = known.stem,
                       // If only the clipboard got the newest version, the saved one is what counts later.
                       .ownFile = known.saved.place.empty() ? known.ownFile : known.unchangedFile,
                       .versions = known.versions,
                       .saved = known.saved,
                       .place = known.place});
        if (all.size() == RecentRemembered) {
            break;
        }
    }
    files_->remember(std::move(all));
}

void App::bringBack(SnipNumber snip) {
    const auto found = known_.find(snip);
    if (found == known_.end()) {
        return;
    }
    Known& known = found->second;
    if (files::stampOf(known.ownFile) == 0) {
        known.ownFile.clear();
        known.unchangedFile.clear();
        toBringBack_ = snip;
        files_->keepCopy(snip, known.recording, known.saved);  // it goes on as soon as that is there
        return;
    }
    begin(snip);
    if (known.isReleased) {
        known.isReleased = !doors_.recorder.keep(known.recording);
    }
    known.isAside = false;  // it was asked for, even if its window is open
    known.picture = pictureOf(snip);
    saving_.cameBack(snip, !known.saved.place.empty());
    copyAgain(snip);
    update();
}

// ---- the GIF editor

bool App::heard(const link::Message& message, HWND from) {
    // The sender waits for the answer, so the work is done afterwards.
    switch (message.what) {
        case What::ComeForward: inbox_.add([this] { doors_.openSettings(); }); return true;
        case What::UseFolder:
            if (message.file.empty()) {
                return false;
            }
            inbox_.add([this, folder = folderAt(message.file)] { chooseFolder(folder); });
            return true;
        case What::SaveGif:
            if (message.recording == 0 || !isFromEditor(message.file, message.isSnip) || !isPlaceFor(message.target, message.file, message.isSnip)) {
                return false;
            }
            // Its handles are only sure to be there while it waits.
            inbox_.add([this, message, from,
                        keepEdited = message.isSnip ? nullptr
                                                    : doors_.recorder.takeEdited(message.recording, from, message.edited)] {
                saveFromEditor(message, from, keepEdited);
            });
            return true;
        case What::CopyGif:
            if (message.recording == 0 || (!message.file.empty() && !isFromEditor(message.file, message.isSnip))) {
                return false;
            }
            inbox_.add([this, message, from] { copyFromEditor(message, from); });
            return true;
        case What::PinSnip:
            if (message.recording == 0 || !message.isSnip || !isFromEditor(message.file, true)) {
                return false;
            }
            inbox_.add([this, message, from] { copyFromEditor(message, from); });
            return true;
        case What::RenewCopy: {
            const auto snip = message.isSnip ? find(message.recording, true) : std::nullopt;
            if (!snip || clipboard_->holds() != *snip) {
                return false;
            }
            if (message.file.empty()) {
                return true;  // it was only the question whether the snip is still there
            }
            if (!isFromEditor(message.file, true)) {
                return false;
            }
            inbox_.add([this, message, from] { copyFromEditor(message, from); });
            return true;
        }
        case What::TakeSnip:
            if (message.recording == 0 || !message.isSnip) {
                return false;
            }
            inbox_.add([this, asks = NewSnips::Asks{from, message.recording}] { takeNew(asks); });
            return true;
        case What::OpenPicture:
        case What::OpenGif:
            if (message.recording == 0 || !message.isSnip || !std::filesystem::path(message.saved.place).is_absolute()) {
                return false;
            }
            inbox_.add([this, message, from] { open(message.saved, message.what == What::OpenGif, {from, message.recording}); });
            return true;
        case What::GifNotSaved:
            inbox_.add([this, message, from] {
                addTrouble({.recording = message.recording, .isSnip = message.isSnip, .editor = from, .why = message.why});
            });
            return true;
        default: return false;  // these are for the editor
    }
}

bool App::isFromEditor(const std::wstring& file, bool isSnip) const {
    // As Windows names them, however they are written, and wherever a link leads. The file may be gone.
    std::error_code unknown;
    const std::filesystem::path own = places_.ownFolder;
    const std::filesystem::path folder = std::filesystem::canonical(isSnip ? own : own / RecordingsFolder, unknown);
    if (unknown || !std::filesystem::path(file).is_absolute()) {
        return false;
    }
    const std::filesystem::path place = std::filesystem::weakly_canonical(file, unknown);
    const std::wstring name = place.filename().wstring();
    const bool isNamedSo = isSnip ? name.starts_with(DrawingName) && name.ends_with(DrawingEnding)
                                  : name.starts_with(L'{') && name.ends_with(UnfinishedGif);
    return !unknown && isNamedSo && place.parent_path() == folder;
}

bool App::isPlaceFor(const std::wstring& target, const std::wstring& file, bool isSnip) {
    const auto format = formatOf(target);
    return target.empty() || (std::filesystem::path(target).is_absolute() && !stemOf(target).empty() && format && (isSnip || format == formatOf(file)));
}

bool App::isKnownAs(const Known& known, std::uint64_t recording, bool isSnip) noexcept {
    return (known.recording == 0) == isSnip && (isSnip ? known.taken : known.recording) == recording;
}

std::optional<SnipNumber> App::find(std::uint64_t recording, bool isSnip) const {
    const auto found = std::ranges::find_if(known_.rbegin(), known_.rend(),
                                            [&](const auto& known) { return isKnownAs(known.second, recording, isSnip); });
    return found == known_.rend() ? std::nullopt : std::optional(found->first);
}

SnipNumber App::numberFor(const link::Message& message) {
    if (const auto known = find(message.recording, message.isSnip)) {
        return *known;
    }
    const SnipNumber snip = next_++;
    (message.isSnip ? known_[snip].taken : known_[snip].recording) = message.recording;
    return snip;
}

std::wstring App::stemFor(Known& known, const files::Moment& now) {
    if (known.stem.empty()) {
        known.stem = names_.next(known.recording != 0 ? FileKind::Gif : FileKind::Snip, now.wall);
    }
    return known.stem;
}

void App::saveFromEditor(const link::Message& message, HWND from, std::function<void()> keepEdited) {
    const SnipNumber snip = numberFor(message);
    Known& known = known_[snip];
    known.change = {.keepEdited = std::move(keepEdited), .hides = message.hides};
    ask(known, from);
    known.isDeleted = false;
    if (known.isReleased) {
        known.isReleased = !doors_.recorder.keep(known.recording);  // its card comes again, with Edit
    }
    // What we know counts more than what the editor was told, since it may have been moved.
    const SavedFile before = known.saved.place.empty() ? message.saved : known.saved;
    const files::Moment now = files::Moment::now();
    if (message.target.empty() && !before.place.empty()) {
        saving_.saveAgain(snip, folderAt(folderOf(before.place)));
        files_->saveAgain(snip, known.recording, message.file, before, now, message.isPart);
        update();
        return;
    }
    if (snip != shown_ && message.isSnip) {
        known.picture.reset();  // it comes with its file
    }
    shown_ = newest_ = snip;
    if (message.target.empty()) {
        // It was never saved, so this is the same as Save on the card.
        const SaveJob job = saving_.saveOnce(snip);
        files_->addFile(snip, known.recording, message.file, stemFor(known, now), now, job.folder, message.isPart);
    } else {
        (void)saving_.saveOnceTo(snip, folderAt(folderOf(message.target)));
        known.stem = std::filesystem::path(message.target).stem().wstring();
        files_->saveAs(snip, known.recording, message.file, message.target, now);
    }
    update();
}

void App::copyFromEditor(const link::Message& message, HWND from) {
    const SnipNumber snip = numberFor(message);
    Known& known = known_[snip];
    ask(known, from);
    if (message.file.empty() && files::stampOf(known.unchangedFile) != 0) {
        // It is as it was recorded or saved, and we have that.
        if (known.ownFile != known.unchangedFile) {
            showUnchanged(snip, known);
        }
        copyAgain(snip, CopyFor::Editor);
        return;
    }
    known.forPins.push_back(message.what == What::PinSnip);
    if (message.file.empty()) {
        files_->keepCopy(snip, known.recording, message.saved);
    } else {
        const files::Moment now = files::Moment::now();
        files_->addCopy(snip, known.recording, message.file, stemFor(known, now), now);
    }
}

// They come in the order in which they were handed over.
bool App::isNextForPin(Known& known) {
    if (known.forPins.empty()) {
        return false;
    }
    const bool isForPin = known.forPins.front();
    known.forPins.pop_front();
    return isForPin;
}

void App::showUnchanged(SnipNumber snip, Known& known) {
    known.ownFile = known.unchangedFile;
    known.picture.reset();
    known.picture = pictureOf(snip);
    smallPictures_.make(snip, [picture = known.picture] { return picture; });
    pins_.play(snip, known.ownFile);
    if (snip == shown_) {
        refreshCard();
    }
    dropPictures();
}

void App::ask(Known& known, HWND from) {
    known.asked = known.editor == from ? known.asked + 1 : 1;
    known.editor = from;
}

void App::answer(Known& known, link::Message message) {
    if (HWND const editor = known.editor) {
        message.isSnip = known.recording == 0;
        message.recording = message.isSnip ? known.taken : known.recording;
        message.saved = known.saved;
        // What couldn't be saved is tried again, and then the editor hears of it once more.
        const bool isOver = message.what != What::GifNotSaved || message.isCopy || message.isLost;
        if (isOver) {
            --known.asked;
        }
        if (known.asked <= 0) {
            known.editor = nullptr;
        }
        (void)link_->send(editor, message);  // it may have ended, which is its own affair
    }
}

// ---- drawing on a snip

void App::draw(SnipNumber snip) {
    Known& known = known_[snip];
    if (known.ownFile.empty()) {
        toDraw_ = snip;  // it is still being written, which is over in a moment
        return;
    }
    toDraw_.reset();
    known.isDrawn = true;
    // What was only copied isn't in the saved file yet.
    const bool isChanged = !known.saved.place.empty() && known.ownFile != known.unchangedFile;
    doors_.draw({.taken = known.taken, .file = known.ownFile, .saved = known.saved, .isChanged = isChanged});
}

// Its window may be open already, by the shortcut.
void App::takeNew(const NewSnips::Asks& asks) {
    newSnips_.asked(asks);
    if (!isSnipping_) {
        doors_.startSnip();
    }
}

// Where a snip goes that was asked for in a window for drawing. Only this decides about it: into a window of its
// own, which stands where the other one was.
void App::landNew(SnipNumber snip) {
    newSnips_.isTaken(snip);
    draw(snip);
}

// It is worked on like one that was taken here, but nothing else knows of it: it gets no card, isn't copied, and is
// none of the recent ones.
void App::open(const SavedFile& file, bool isGif, const NewSnips::Asks& asks) {
    const SnipNumber snip = next_++;
    const files::Moment opened = files::Moment::now();
    Known& known = known_[snip];
    (isGif ? known.recording : known.taken) = opened.fileTime;
    known.stopped = opened;
    known.stem = stemOf(file.place);
    known.saved = file;
    known.isOpened = known.isDrawn = true;
    newSnips_.isThere(snip, asks);
    toOpen_.insert(snip);
    files_->keepCopy(snip, known.recording, known.saved);
}

// Our own copy of it is there.
void App::openKept(SnipNumber snip) {
    Known& known = known_[snip];
    known.unchangedFile = known.ownFile;
    if (!formatOf(known.saved.place)) {
        known.saved = {};  // Windows could read it, but it isn't a kind that is written here
    }
    if (known.recording == 0) {
        draw(snip);
    } else if (known.picture = firstPictureIn(known.ownFile); known.picture) {
        edit(snip);
        dropPictures();
    } else {
        noWindowFor(snip);
    }
}

// The card of a new one is there instead. The window that asked for it goes on.
void App::noWindowFor(SnipNumber snip) {
    known_[snip].isAside = known_[snip].isDrawn = false;
    newSnips_.hasNoWindow(snip);
}

void App::pin(SnipNumber snip) {
    const Known& known = known_[snip];
    const auto picture = pictureOf(snip);
    if (!picture) {
        return;  // it is neither here nor on disk, which only a full disk can bring about
    }
    // It may have been cropped since, so only its corner counts.
    const int width = static_cast<int>(picture->width());
    const int height = static_cast<int>(picture->height());
    Point corner{known.place.left, known.place.top};
    if (known.place.empty()) {
        // From before the app was started again. Nobody knows where it was, so it goes to the middle.
        corner = {std::max(0, (GetSystemMetrics(SM_CXSCREEN) - width) / 2),
                  std::max(0, (GetSystemMetrics(SM_CYSCREEN) - height) / 2)};
    }
    const bool isGif = known.recording != 0;
    const bool isNew = !pins_.find(snip);
    pins_.add(snip, isGif ? Pins::Kind::Gif : Pins::Kind::Snip, picture,
              {corner.x, corner.y, corner.x + width, corner.y + height}, known.stem);
    if (isNew && hints_.wants(Hint::FirstPin, settings_)) {
        pins_.explain(snip);
        changeHints([](Hints& hints) { hints.done(Hint::FirstPin); });
    }
    if (isGif && isNew && !known.ownFile.empty()) {
        pins_.play(snip, known.ownFile);  // or it comes with kept()
    }
}

// ---- the menu of a snip or a GIF, the same on its card and on its pin

Folder App::folderToSave(bool isOnPin) const {
    // As the button on the card says, or as the window for drawing would do it.
    return isOnPin && saving_.chosen() ? *saving_.chosen() : saving_.lastUsed();
}

std::vector<Folder> App::foldersFor(const Known& known) const {
    const std::wstring path = known.movesTo.empty() ? folderOf(known.saved.place) : known.movesTo;
    std::vector<Folder> folders;
    for (const std::wstring& each : folders_.numbered) {
        if (!each.empty() && each != path) {
            folders.push_back(folderAt(each));
        }
    }
    return folders;
}

bool App::canSave(SnipNumber snip, const Known& known) const {
    // One whose file was deleted counts as saved there, but can be saved once more as long as we have it.
    return known.saved.place.empty() && (saving_.canSave(snip) || (!known.ownFile.empty() && !saving_.isWaiting(snip)));
}

SnipFacts App::factsOf(SnipNumber snip, bool isOnPin) const {
    std::optional<SnipFacts::Pin> itsPin;
    if (const ui::PinWindow* const pin = isOnPin ? pins_.find(snip) : nullptr) {
        itsPin = {.isActualSize = pin->shape().isRealSize(), .canHaveBorder = pin->canHaveBorder(), .frame = pinFrame(), .pins = pins_.count()};
    }
    const auto found = known_.find(snip);
    if (found == known_.end()) {
        return {.pin = itsPin, .isThere = false};  // such as a GIF that couldn't be made
    }
    const Known& known = found->second;
    const bool isGif = known.recording != 0;
    SnipFacts facts{.pin = itsPin,
                    .isGif = isGif,
                    .isFinishing = saving_.isFinishing(snip),
                    .canRead = !isGif && doors_.canRead(),
                    .canEdit = canEdit(snip),
                    .isSaved = !known.saved.place.empty(),
                    .isFolderChosen = saving_.chosen().has_value()};
    if (itsPin) {
        facts.isPlaying = pins_.isPlaying(snip);
    }
    if (canSave(snip, known)) {
        facts.savesTo = folderToSave(isOnPin).name;
        facts.saveKeys = settings_.saveKeys.isOn && saving_.isLast(snip) ? keysOf(settings_.saveKeys) : std::wstring{};
    }
    facts.pinKeys = settings_.pinKeys.isOn && snip == newest_ ? keysOf(settings_.pinKeys) : std::wstring{};
    return facts;
}

std::optional<std::size_t> App::showMenu(POINT at, const std::vector<MenuLine>& lines) const {
    HWND const before = places_.isTest ? nullptr : GetForegroundWindow();
    const auto chosen = doors_.showMenu(at, lines);
    if (before && GetForegroundWindow() != before && isInFront()) {
        SetForegroundWindow(before);
    }
    return chosen;
}

void App::openMenu(POINT at) {
    const SnipNumber snip = onCard().value_or(0);  // another may be taken while the menu is open
    SnipFacts facts = factsOf(snip, false);
    const auto folders = facts.isSaved ? foldersFor(known_[snip]) : std::vector<Folder>{};
    std::ranges::transform(folders, std::back_inserter(facts.folders), &Folder::name);
    const auto items = snipMenu(facts);
    const Held held(preview_);
    if (const auto chosen = showMenu(at, linesOf(items))) {
        doFromMenu(snip, items[*chosen], folders, false);
    }
}

void App::openPinMenu(SnipNumber snip, POINT at) {
    if (!pins_.find(snip)) {
        return;
    }
    SnipFacts facts = factsOf(snip, true);
    const auto folders = facts.isSaved ? foldersFor(known_[snip]) : std::vector<Folder>{};
    std::ranges::transform(folders, std::back_inserter(facts.folders), &Folder::name);
    const auto items = snipMenu(facts);
    if (const auto chosen = showMenu(at, linesOf(items))) {
        // Not at once, because this comes from inside a message to the pin, which may go meanwhile.
        inbox_.add([this, snip, item = items[*chosen], folders] { doFromMenu(snip, item, folders, true); });
    }
}

bool App::pressOnPin(SnipNumber snip, std::uint8_t key, bool isShift) {
    const auto item = itemFor(snipMenu(factsOf(snip, true)), key, isShift);
    if (item) {
        inbox_.add([this, snip, item = *item] { doFromMenu(snip, item, {}, true); });
    }
    return item.has_value();
}

void App::doFromMenu(SnipNumber snip, const SnipItem& item, const std::vector<Folder>& folders, bool isOnPin) {
    using Do = SnipItem::Do;
    using To = StartOrder::Give::To;
    const ui::PinWindow* const pin = isOnPin ? pins_.find(snip) : nullptr;
    if (item.what == Do::Settings) {
        doors_.openSettings();
        return;
    }
    const bool isAboutPins = item.what == Do::ActualSize || item.what == Do::Border || item.what == Do::Shadow || item.what == Do::Close || item.what == Do::CloseAll;
    if ((isOnPin && !pin) || (!isAboutPins && !known_.contains(snip))) {
        return;
    }
    const auto closeUnneeded = [this] {
        releaseUnneeded();
        dropUnneeded();
    };
    HWND const window = pin ? pin->window() : preview_.window();
    switch (item.what) {
        case Do::Pause:
        case Do::Play: pins_.playOrPause(snip); return;
        case Do::Copy:
            copyAgain(snip);
            if (onCard() == snip) {
                saving_.ownCardCopied();
                refreshCard();
            }
            return;
        case Do::CopyText: copyWords(snip); return;
        case Do::Pin: this->pin(snip); return;
        case Do::Draw: draw(snip); return;
        case Do::Edit: edit(snip); return;
        case Do::Save:
            if (!canSave(snip, known_[snip])) {
                return;  // it got a file while the menu was open
            }
            showCardOf(snip);
            saving_.hasNoFile(snip);
            if (const auto job = saving_.saveTo(snip, folderToSave(isOnPin))) {
                save({*job});
            }
            update();
            return;
        case Do::SaveAs: saveAs(snip); return;
        case Do::Move: {
            std::optional<Folder> folder;
            if (static_cast<std::size_t>(item.number) < folders.size()) {
                folder = folders[static_cast<std::size_t>(item.number)];
            } else if ((folder = pickFolder(snip))) {
                number(*folder);
            }
            if (folder && known_.contains(snip)) {
                showCardOf(snip);
                move(snip, *folder);
                update();
            }
            return;
        }
        case Do::OpenFolder: doors_.openFolder(folderOf(known_[snip].saved.place)); return;
        case Do::Share: give({snip, To::Share, window, now()}); return;
        case Do::Print: give({snip, To::Print, window, now()}); return;
        case Do::OpenWith: give({snip, To::OpenWith, window, now()}); return;
        case Do::Delete:
            remove(snip);
            if (isOnPin && known_[snip].isDeleted) {
                pins_.close(snip);
                closeUnneeded();
            }
            return;
        case Do::ActualSize: pins_.toRealSize(snip); return;
        case Do::Border:
            changeSettings([width = item.number](Settings& settings) { settings.pinBorder = width; });
            showLook();
            return;
        case Do::Shadow:
            changeSettings([](Settings& settings) { settings.pinShadow = !settings.pinShadow; });
            showLook();
            return;
        case Do::Close:
            pins_.close(snip);
            closeUnneeded();
            return;
        default:
            pins_.closeAll();
            closeUnneeded();
            return;
    }
}

void App::showCardOf(SnipNumber snip) {
    if (onCard() == snip) {
        return;
    }
    if (notice_ && notice_->canceled == 0) {
        dropNotice();  // one that offers a canceled recording comes first, or that would be lost
    }
    said_.reset();
    saving_.cameBack(snip, !known_[snip].saved.place.empty(), true);
}

void App::saveAs(SnipNumber snip) {
    if (std::exchange(isPicking_, true)) {
        return;  // one of Windows' windows for files is open already
    }
    const Known& known = known_[snip];
    const bool isSnip = known.recording == 0;
    picksFor_ = snip;
    const auto place = doors_.pickPlace(isSnip ? FileKind::Snip : FileKind::Gif, known.saved.place,
                                        known.saved.place.empty() ? known.stem : stemOf(known.saved.place));
    isPicking_ = false;
    picksFor_ = 0;
    if (!place || place->empty() || !known_.contains(snip) || !isPlaceFor(*place, isSnip ? L".png" : L".gif", isSnip)) {
        dropUnneeded();  // it was only still needed for that
        return;
    }
    showCardOf(snip);
    (void)saving_.saveOnceTo(snip, folderAt(folderOf(*place)));
    known_[snip].stem = stemOf(*place);
    files_->saveOwnAs(snip, known_[snip].recording, known_[snip].ownFile, *place);
    update();
}

void App::move(SnipNumber snip, const Folder& folder) {
    known_[snip].movesTo = folder.path;
    files_->move(snip, folder);
    saving_.moved(snip, folder);
}

void App::give(const Gives& wish) {
    const Known& known = known_[wish.snip];
    if (known.ownFile.empty() && known.saved.place.empty()) {
        if (known.isNotKept) {
            couldNotGive(wish.to);
        } else {
            toGive_ = wish;  // it is still being written, which is over in a moment
        }
        return;
    }
    // The saved file itself if it shows the same, so that what another program changes in it isn't lost on a copy.
    // Not while a newer version waits for that folder.
    const bool isAsSaved = (known.ownFile.empty() || known.ownFile == known.unchangedFile) && !saving_.isWaiting(wish.snip);
    const std::uint64_t lasts = settings_.keepSnipsForADay ? files::Day : files::ShortestGiven;
    reading_.add([this, wish, saved = isAsSaved ? known.saved : SavedFile{}, own = known.ownFile, lasts] {
        std::wstring file;
        try {
            if (isOnThisPc(saved.place) && files::stampOf(saved.place) == saved.stamp) {
                file = saved.place;
            } else if (const auto bytes = files::readWhole(own.empty() ? saved.place : own)) {
                const std::wstring name = nameOf(own.empty() ? saved.place : own);
                file = files::giveCopy(places_.ownFolder, name, *bytes, lasts).path;
            }
        } catch (const std::exception&) {
            file.clear();  // too little memory, which is told in the same way
        }
        inbox_.add([this, wish, file] {
            constexpr Time Longest = std::chrono::seconds(5);
            if (isSnipping_ || now() - wish.since > Longest) {
                return;  // the person has gone on, and nothing may come up in the middle of that
            }
            if (file.empty() || !doors_.give({.to = wish.to, .file = file, .window = reinterpret_cast<std::uintptr_t>(wish.window)})) {
                couldNotGive(wish.to);
            }
        });
    });
}

void App::couldNotGive(StartOrder::Give::To to) {
    using To = StartOrder::Give::To;
    const Text what = to == To::Share ? Text::CouldNotShare : to == To::Print ? Text::CouldNotPrint : Text::CouldNotOpenWith;
    show({.card = noticeCard(what, std::nullopt), .picture = {}, .where = {}});
}

std::shared_ptr<const Image> App::pictureOf(SnipNumber snip) const {
    const auto found = known_.find(snip);
    if (found == known_.end()) {
        return nullptr;
    }
    const Known& known = found->second;
    if (known.picture) {
        return known.picture;
    }
    if (known.recording != 0) {
        return firstPictureIn(known.ownFile);
    }
    const auto* const pin = pins_.find(snip);
    return pin ? pin->picture() : pictureIn(known.ownFile);
}

void App::editorEnded(std::uint64_t recording, bool crashed, bool wasSnip) {
    if (const auto snip = find(recording, wasSnip)) {
        newSnips_.hasNoWindow(*snip);  // unless it had one
    }
    setOpen(recording, wasSnip, false);
    if (crashed) {
        addTrouble({.recording = recording, .isSnip = wasSnip, .editor = nullptr, .why = {}});
    } else {
        refreshCard();
    }
    dropUnneeded();
    dropWhatWasHidden();
}

void App::editorOpened(std::uint64_t recording, bool isSnip) {
    setOpen(recording, isSnip, true);
    if (const auto snip = find(recording, isSnip)) {
        newSnips_.hasWindow(*snip);
    }
    refreshCard();
}

void App::setOpen(std::uint64_t recording, bool isSnip, bool isOpen) {
    for (auto& [snip, known] : known_) {
        if (isKnownAs(known, recording, isSnip)) {
            known.isAside = isOpen;
            known.isDrawn = known.isDrawn && isOpen;
        }
    }
}

// Two editors can be in trouble at once, and neither may lose its changes without a word.
void App::addTrouble(EditorTrouble trouble) {
    if (const auto snip = find(trouble.recording, trouble.isSnip)) {
        trouble.picture = pictureOf(*snip);
        trouble.where = known_[*snip].place;
    }
    const auto known = std::ranges::find_if(troubles_, [&](const EditorTrouble& each) {
        return each.recording == trouble.recording && each.isSnip == trouble.isSnip;
    });
    if (known != troubles_.end()) {
        *known = std::move(trouble);
    } else {
        troubles_.push_back(std::move(trouble));
    }
    update();
}

// ---- the preview

std::optional<SnipNumber> App::onCard() const {
    const auto about = troubles_.empty() && !notice_ ? saving_.about() : std::nullopt;
    return about && known_.contains(*about) ? about : std::nullopt;
}

std::optional<Card> App::card() const {
    if (!troubles_.empty()) {
        // Only an editor that is still there can go on with the changes.
        const EditorTrouble& trouble = troubles_.front();
        const bool isThere = trouble.editor && IsWindow(trouble.editor);
        return changesNotSavedCard(isThere ? std::optional(trouble.why) : std::nullopt, trouble.isSnip);
    }
    if (notice_) {
        return notice_->card;
    }
    auto card = saving_.card();
    if (card) {
        if (said_ && said_->snip == shown_ && !saving_.showsFailure()) {
            card->lines = {std::wstring(text(said_->words))};
        }
        if (firstSnip_ && firstSnip_->snip == shown_ && saysCopied(card)) {
            card->atRest = text(Text::CopiedAndMore);
        }
        keepWantedButtons(*card, settings_);
        const auto known = known_.find(shown_);
        card->showsButtons = known != known_.end() && known->second.isByTouch;
        if (known != known_.end() && known->second.recording != 0) {
            // A GIF is edited, not drawn on, and only once it is whole.
            if (!canEdit(shown_)) {
                std::erase_if(card->offers, [](const Card::Offer& offer) { return offer.button == Button::Draw; });
            }
            for (Card::Offer& offer : card->offers) {
                if (offer.button == Button::Draw) {
                    offer.words = text(Text::EditGif);
                }
            }
        }
    }
    return card;
}

void App::lookForFolders() {
    looksForFolders_.stop();
    const auto wanted = saving_.waitedFor();
    if (wanted.empty() || std::exchange(isLookingForFolders_, true)) {
        return;
    }
    looking_.add([this, wanted] {
        std::vector<Folder> there;
        std::ranges::copy_if(wanted, std::back_inserter(there),
                             [](const Folder& folder) { return GetFileAttributesW(folder.path.c_str()) != INVALID_FILE_ATTRIBUTES; });
        inbox_.add([this, there = std::move(there)] {
            isLookingForFolders_ = false;
            for (const Folder& folder : there) {
                if (const auto job = saving_.tryAgain(folder)) {
                    files_->save(*job);
                }
            }
            update();
        });
    });
}

// Everything that depends on what was just done. Each of them knows if nothing is new to it.
void App::update() {
    keepFolders();
    refreshCard();
    refreshTray();
    releaseUnneeded();
    dropPictures();
    if (saving_.waiting() > 0 && !looksForFolders_.isSet() && !isLookingForFolders_) {
        looksForFolders_.set(std::chrono::seconds(10));
    }
}

void App::refreshCard() {
    // One card can have been over another, which is about another snip.
    if (const auto about = onCard(); about && shown_ != *about) {
        shown_ = *about;
        known_[shown_].picture = pictureOf(shown_);  // mostly gone from memory by then
    }
    auto card = this->card();
    if (!card) {
        preview_.hide();
        inPreview_.reset();
        playOnCard();
        return;
    }
    std::shared_ptr<const Image> picture;
    Rect where;
    if (!troubles_.empty()) {
        picture = troubles_.front().picture;
        where = troubles_.front().where;
    } else if (notice_) {
        picture = notice_->picture;
        where = notice_->where;
    } else if (const auto known = known_.find(shown_); known != known_.end()) {
        picture = known->second.picture;
        where = known->second.place;
    }
    const bool isOther = picture != inPreview_;
    if (isOther) {
        if (!picture) {
            preview_.hide();  // or the one before would stay on a card that has none
        }
        inPreview_ = picture;
    }
    // Only a card about a snip or a GIF ever steps aside, and none that has to be seen.
    const bool isAside = onCard() && !card->staysOpen && known_[shown_].isAside;
    preview_.show(std::move(*card), isOther ? picture : nullptr, isOther ? where : Rect{});
    // Only now, or for a moment the card from before would be back.
    preview_.setAside(isAside);
    playOnCard();
}

// A finished GIF moves on its card too. Before that, and for all else, one picture is there.
void App::playOnCard() {
    const auto about = inPreview_ ? onCard() : std::nullopt;
    const std::wstring file = about && known_[*about].recording != 0 ? known_[*about].ownFile : std::wstring{};
    if (file.empty()) {
        if (std::exchange(cardGif_, nullptr)) {
            preview_.setGif({}, false);  // its last picture stays, and nothing is left to play
        }
        cardGifFile_.clear();
        return;
    }
    if (file == cardGifFile_) {
        return;
    }
    cardGifFile_ = file;
    const bool standsStill = cardGif_ ? cardGif_->isPaused() : !look_.look().animations;
    cardGif_ = std::make_unique<ShownGif>(
        preview_.window(),
        [this, isFirst = true](std::shared_ptr<const Image> picture) mutable {
            preview_.setPicture(std::move(picture));
            if (std::exchange(isFirst, false)) {
                preview_.setGif(gifWords(cardGif_->length()), cardGif_->isPaused());
            }
        },
        [this](std::function<void()> work) { inbox_.add(std::move(work)); }, standsStill);
    cardGif_->setResting(pins_.isResting());
    cardGif_->play(file);
}

void App::rest(Pins::Rest reason, bool on) {
    pins_.rest(reason, on);
    if (cardGif_) {
        cardGif_->setResting(pins_.isResting());
    }
}

PinFrame App::pinFrame() const noexcept {
    return {.border = settings_.pinBorder, .isAccent = settings_.pinBorderColor == 0, .hasShadow = settings_.pinShadow};
}

void App::showLook() {
    preview_.setLook(look_.look(), lookOf(settings_) == Look::LikeWindows);
    pins_.setLook(look_.look());
    pins_.setOnEveryDesktop(settings_.pinOnEveryDesktop);
    pins_.setFrame(pinFrame());
}

void App::pressed(Button button) {
    said_.reset();
    if (firstSnip_ && onCard() == firstSnip_->snip) {
        firstSnip_.reset();  // whoever presses something there needs no hint any more
        changeHints([](Hints& hints) { hints.done(Hint::FirstSnip); });
        refreshCard();
    }
    switch (button) {
        case Button::TakeSnip:
            dropNotice();
            update();
            doors_.startSnip();
            return;
        case Button::Settings:
            dropNotice();
            update();
            doors_.openSettings();
            return;
        case Button::StopSaving: saving_.choose(std::nullopt); break;
        case Button::Undo: saving_.undoStop(); break;
        case Button::SaveTo:
            if (const auto job = saving_.saveShown()) {
                save({*job});
            }
            break;
        case Button::SaveElsewhere: {
            const auto snip = onCard();  // another may be taken while the folder is chosen
            const auto folder = snip ? chooseForCard(button, *snip) : std::nullopt;
            if (folder && known_.contains(*snip)) {
                if (const auto job = saving_.saveTo(*snip, *folder)) {
                    save({*job});
                }
            }
            break;
        }
        case Button::UndoCancel:
            if (notice_) {
                // Not dropped before, because that would forget it. What it was stopped with comes next.
                doors_.recorder.undoCancel(notice_->canceled);
                notice_.reset();
            }
            break;
        case Button::Copy:
            copyAgain(shown_);
            saving_.ownCardCopied();
            break;
        case Button::SaveTheseToo: save(saving_.saveTheseToo()); break;
        case Button::ChooseFolder:
            if (const auto folder = pickFolder()) {
                save(saving_.chooseForWaiting(*folder));
            }
            break;
        case Button::OpenFolder: doors_.openFolder(saving_.lastUsed().path); return;
        case Button::EditAgain:
            if (!troubles_.empty()) {
                EditorTrouble& trouble = troubles_.front();
                link::Link::letComeForward(trouble.editor);
                if (link_->send(trouble.editor,
                                {.what = What::ShowEditor, .recording = trouble.recording, .isSnip = trouble.isSnip})) {
                    troubles_.pop_front();  // it is in the person's hands again
                } else {
                    trouble.editor = nullptr;
                }
            }
            break;
        case Button::Pin: pin(shown_); return;
        case Button::Draw:
            if (const auto known = known_.find(shown_); known != known_.end()) {
                known->second.recording != 0 ? edit(shown_) : draw(shown_);
            }
            return;
        case Button::Move: {
            const SnipNumber snip = shown_;  // another may be taken while the folder is chosen
            const auto folder = chooseForCard(button, snip);
            if (folder && known_.contains(snip)) {
                move(snip, *folder);
            }
            break;
        }
        case Button::More: {
            const Rect at = preview_.placeOf(button);
            openMenu({at.left, at.top});
            return;
        }
        default: return;
    }
    update();
}

void App::cardClosed() {
    said_.reset();
    inPreview_.reset();  // the preview has let go of it too
    if (!troubles_.empty()) {
        // Closing this card drops the changes. No other card ever ends an editor.
        const EditorTrouble trouble = troubles_.front();
        troubles_.pop_front();
        if (trouble.editor) {
            (void)link_->send(trouble.editor,
                              {.what = What::EndEditor, .recording = trouble.recording, .isSnip = trouble.isSnip});
        }
    } else if (notice_) {
        dropNotice();
    } else {
        endFirstSnip();
        saving_.cardClosed();
        notCopied_.reset();
    }
    update();  // something may have been hidden behind it
    dropUnneeded();
}

void App::dragOut() {
    if (const auto snip = onCard(); snip && !known_[*snip].ownFile.empty()) {
        const auto picture = preview().picture();
        doors_.dragOut(known_[*snip].ownFile, picture ? *picture : Image());
    }
}

void App::remove(SnipNumber snip) {
    const SavedFile file = known_[snip].saved;
    const std::wstring& place = file.place;
    const std::uint64_t stamp = files::stampOf(place);
    // Another snip can have taken its place by another way there, as through a drive letter for a folder on a server.
    const bool isAnothers = stamp != 0 && stamp != file.stamp && std::ranges::any_of(known_, [&](const auto& each) {
        return each.first != snip && each.second.saved.stamp == stamp && isSamePlace(nameOf(each.second.saved.place), nameOf(place));
    });
    if ((isAnothers || doors_.recycle(place)) && known_[snip].saved.place == place) {
        known_[snip].saved = {};
        known_[snip].isDeleted = true;
        files_->forgetSaved(snip, true);
        saving_.deleted(snip);
        rememberRecent();
        if (snip == shown_) {
            saving_.cardClosed();  // there is nothing left that the card could say or do
            update();
        }
        releaseUnneeded();
        dropUnneeded();
    }
}

// ---- folders

std::optional<Folder> App::pickFolder(SnipNumber snip) {
    // Everything goes on while the window for it is open, also a second click on the same button.
    if (std::exchange(isPicking_, true)) {
        return std::nullopt;
    }
    picksFor_ = snip;
    const auto folder = doors_.pickFolder();
    isPicking_ = false;
    picksFor_ = 0;
    if (!folder) {
        dropUnneeded();  // one may only still have been needed for that
    }
    return folder;
}

void App::chooseFolder(std::optional<Folder> folder) {
    saving_.choose(std::move(folder));
    update();
}

void App::number(const Folder& folder) {
    FolderSettings now = folders_;
    if (now.add(folder.path)) {
        store_.saveFolders(now, folders_);
        folders_ = std::move(now);
    }
}

void App::addFolder(const Folder& folder) {
    number(folder);
    chooseFolder(folder);
}

std::optional<Folder> App::chooseForCard(Button button, SnipNumber snip) {
    std::vector<MenuLine> lines;
    const std::vector<Folder> folders = foldersFor(known_[snip]);
    for (const Folder& folder : folders) {
        lines.push_back({.words = folder.name});
    }
    const Held held(preview_);
    if (!folders.empty()) {
        lines.push_back({.words = std::wstring(text(Text::ChooseFolderMenu)), .startsGroup = true});
        const Rect at = preview_.placeOf(button);
        const auto line = showMenu({at.left, at.top}, lines);
        if (!line || *line < folders.size()) {
            return line ? std::optional(folders[*line]) : std::nullopt;
        }
    }
    auto chosen = pickFolder(snip);
    if (chosen) {
        number(*chosen);
    }
    return chosen;
}

bool App::chooseNumber(int number) {
    if (number == 0) {
        chooseFolder(std::nullopt);
        return true;
    }
    if (number > static_cast<int>(FolderSettings::Most) || folders_.numbered[static_cast<std::size_t>(number) - 1].empty()) {
        return false;  // so a slip never changes where snips go
    }
    chooseFolder(folderAt(folders_.numbered[static_cast<std::size_t>(number) - 1]));
    return true;
}

void App::saveLast() {
    if (const auto job = saving_.saveLast()) {
        save({*job});
    }
    update();
}

void App::showPanel(bool shown) {
    changeSettings([shown](Settings& settings) { settings.showPanel = shown; });
}

void App::changeSettings(const std::function<void(Settings&)>& how) {
    const Settings before = settings_;
    how(settings_);
    store_.save(settings_, before);
}

void App::pinLast() {
    // While an area is chosen, a pin would lie on top of everything that can be chosen.
    if (!isSnipping_ && known_.contains(newest_)) {
        pin(newest_);
    }
}

void App::setSnipping(bool snipping) {
    isSnipping_ = snipping;
    preview_.setSnipping(snipping);
    rest(Pins::Rest::Choosing, snipping);
    if (!snipping) {
        newSnips_.choosingEnds();
    }
}

void App::recordingComes() {
    if (const auto card = this->card(); card && !card->staysOpen) {
        cardClosed();
    }
}

void App::save(const std::vector<SaveJob>& jobs) {
    for (const SaveJob& job : jobs) {
        files_->save(job);
    }
}

void App::keepFolders() {
    FolderSettings now = folders_;
    now.chosen = saving_.chosen() ? saving_.chosen()->path : std::wstring{};
    now.lastUsed = saving_.lastUsed().path;
    if (!now.chosen.empty() && !now.hasNumber(now.chosen)) {
        now.other = now.chosen;
    }
    store_.saveFolders(now, folders_);
    folders_ = std::move(now);
    if (!folders_.other.empty() || std::ranges::any_of(folders_.numbered, [](const std::wstring& path) { return !path.empty(); })) {
        changeHints([](Hints& hints) { hints.done(Hint::Folder); });  // whoever has one knows about them
    }
}

// ---- hints for someone new

void App::changeHints(const std::function<void(Hints&)>& how) {
    const std::uint32_t before = hints_.seen();
    how(hints_);
    if (hints_.seen() != before) {
        store_.saveHints(hints_.seen());
    }
}

void App::startHintsOver() {
    changeHints([](Hints& hints) { hints.startOver(); });
}

void App::hintShown(Hint hint, bool wasLong) {
    changeHints([&](Hints& hints) { hints.shown(hint, wasLong); });
}

void App::endFirstSnip() {
    if (const auto first = std::exchange(firstSnip_, std::nullopt)) {
        constexpr std::chrono::seconds LongEnough{3};
        hintShown(Hint::FirstSnip, now() - first->since >= LongEnough);
    }
}

bool App::welcome() {
    if (!hints_.wants(Hint::Welcome, settings_)) {
        return false;
    }
    changeHints([](Hints& hints) { hints.done(Hint::Welcome); });
    show({.card = welcomeCard(keysOf(settings_.takeKeys)), .picture = {}, .where = {}});
    return true;
}

std::optional<Time> App::seriesUntil() const {
    return hints_.wants(Hint::Folder, settings_) ? hints_.seriesUntil() : std::nullopt;
}

// ---- settings, Windows' look, and the person coming and going

void App::readSettingsAgain() {
    store_.watch().listenAgain();
    settingsChange_.again();
    const Settings before = std::exchange(settings_, store_.load());
    if (settings_.explorerMenu != before.explorerMenu) {
        doors_.showInExplorer(settings_.explorerMenu);
    }
    changeHints([&](Hints& hints) { hints.settingsChanged(before, settings_); });
    doors_.useShortcuts(settings_);
    const FolderSettings now = store_.loadFolders();
    const bool isOther = now.chosen != folders_.chosen;
    folders_ = now;
    if (isOther) {
        saving_.choose(now.chosen.empty() ? std::nullopt : std::optional(folderAt(now.chosen)));
    }
    showLook();
    refreshCard();
    refreshTray();
    releaseUnneeded();
    dropUnneeded();
}

void App::readLookAgain() {
    const bool isOther = look_.readAgain();
    lookChange_.again();
    if (isOther) {
        showLook();
        refreshTray();
    }
}

void App::setAway(bool away) {
    preview_.setAway(away);
    rest(Pins::Rest::Away, away);
    if (away) {
        return;
    }
    doors_.useShortcuts(settings_);  // the app that had one may be gone
    lookForFolders();  // a drive may have come with the person
    // Windows lets nobody have the clipboard while the PC is locked.
    if (const auto snip = std::exchange(notCopied_, std::nullopt)) {
        saving_.copied(true);
        copyAgain(*snip);
        update();
    }
}

// ---- the icon beside the clock

TrayState App::trayState() const {
    TrayState state;
    for (std::size_t i = 0; i < FolderSettings::Most; ++i) {
        if (!folders_.numbered[i].empty()) {
            state.folders.push_back({.number = static_cast<int>(i) + 1, .name = folderName(folders_.numbered[i])});
        }
    }
    if (const auto& chosen = saving_.chosen()) {
        state.chosen = chosen->name;
        const auto found = std::ranges::find(folders_.numbered, chosen->path);
        if (found != folders_.numbered.end()) {
            state.chosenNumber = static_cast<int>(found - folders_.numbered.begin()) + 1;
        }
    }
    if (const std::wstring& other = folders_.other; !other.empty() && !folders_.hasNumber(other) && (!saving_.chosen() || saving_.chosen()->path != other)) {
        state.other = folderName(other);
    }
    state.waiting = saving_.waiting();
    state.newSnipKeys = settings_.takeKeys.isOn ? keysOf(settings_.takeKeys) : std::wstring{};
    state.recorder = doors_.recorder.trayLines();
    return state;
}

void App::refreshTray() {
    doors_.changed();  // whatever changes the tray changes the toolbar too
    if (!tray_) {
        return;
    }
    const TrayState state = trayState();
    if (showsTrayIcon(settings_, state)) {
        tray_->show(look_.look(), state.chosen.has_value(), trayTip(state));
    } else {
        tray_->hide();
    }
}

void App::trayChosen(const TrayItem& item) {
    using Do = TrayItem::Do;
    switch (item.what) {
        case Do::Recording: doors_.recorder.trayChosen(item.number); return;
        case Do::ShowWaiting:
            saving_.showWaiting();
            refreshCard();
            return;
        case Do::NewSnip: doors_.startSnip(); return;
        case Do::ClipboardOnly: chooseFolder(std::nullopt); return;
        case Do::Folder:
            if (item.number > 0) {
                (void)chooseNumber(item.number);
            } else if (!item.isChosen) {
                chooseOtherFolder();
            }
            return;
        case Do::ChooseFolder:
            if (const auto folder = pickFolder()) {
                addFolder(*folder);
            }
            return;
        case Do::Recent: bringBack(static_cast<SnipNumber>(item.number)); return;
        case Do::Settings: doors_.openSettings(); return;
        case Do::Exit: doors_.end(); return;
        default: return;
    }
}

}  // namespace snip::app
