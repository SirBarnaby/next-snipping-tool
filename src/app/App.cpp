#include "app/App.h"

#include "core/FileNames.h"
#include "core/PreviewMenu.h"
#include "files/Png.h"
#include "text/Text.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace snip::app {

using Button = Card::Button;
using What = link::Message::What;

App::App(Places places, Doors doors)
    : places_(std::move(places)),
      doors_(std::move(doors)),
      store_(places_.registry),
      settings_(store_.load()),
      folders_(store_.loadFolders()),
      saving_(folders_.lastUsed.empty() ? places_.usualFolder : folderAt(folders_.lastUsed)),
      preview_({.pressed = [this](Button button) { pressed(button); },
                .clicked = [this] { pressed(Button::Draw); },
                .draggedOut = [this] { dragOut(); },
                .menuWanted = [this](POINT at) { openMenu(at); },
                .closed = [this] { cardClosed(); }},
               {.unseen = places_.isTest}),
      pins_({.openMenu = [this](SnipNumber snip, POINT at) { openPinMenu(snip, at); },
             .copy = [this](SnipNumber snip) { copyAgain(snip); },
             .later = [this](std::function<void()> work) { inbox_.add(std::move(work)); }},
            places_.isTest) {
    if (!places_.isTest) {
        clipboard_ = std::make_unique<clipboard::Clipboard>(
            [this](SnipNumber snip, bool worked) { inbox_.add([this, snip, worked] { copied(snip, worked); }); });
        tray_ = std::make_unique<TrayIcon>([this] { return trayMenu(trayState()); },
                                           [this](const TrayItem& item) { trayChosen(item); });
    }
    files_ = std::make_unique<files::SnipFiles>(places_.ownFolder, fileEvents(), files::writeNew, places_.usualFolder.path);
    next_ = files_->firstFreeNumber();
    shown_ = next_ - 1;
    // What was still waiting when the app ended, or crashed, is tried again at once.
    for (const auto& left : files_->leftFromBefore()) {
        known_[left.snip] = {.recording = left.recording, .taken = left.taken, .stem = left.stem, .ownFile = left.ownFile};
        saving_.goOn({.snip = left.snip, .folder = left.folder});
        files_->save({.snip = left.snip, .folder = left.folder});
    }
    if (!folders_.chosen.empty()) {
        saving_.choose(folderAt(folders_.chosen));
    }
    cleanedUp_ = files::Moment::now().fileTime;
    files_->cleanUp(!settings_.keepSnipsForADay, {});
    showLook();
    link_ = std::make_unique<link::Link>(
        link::Role::App, [this](const link::Message& message, HWND from) { return heard(message, from); }, places_.apart);
    refreshTray();
    doors_.showInExplorer(settings_.explorerMenu);
    doors_.useShortcuts(settings_);
}

void App::run() {
    while (step(INFINITE)) {
    }
}

bool App::step(DWORD longestWaitMs) {
    if (isClosed_) {
        return false;
    }
    const HANDLE changes[] = {store_.watch().changed(), look_.changed()};
    const DWORD got = MsgWaitForMultipleObjectsEx(static_cast<DWORD>(std::size(changes)), changes, longestWaitMs, QS_ALLINPUT,
                                                  MWMO_INPUTAVAILABLE);
    if (got == WAIT_OBJECT_0) {
        readSettingsAgain();
    } else if (got == WAIT_OBJECT_0 + 1) {
        readLookAgain();
    }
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
    files_->finish(Longest);
    clipboard_.reset();
}

// ---- a snip and a GIF

SnipNumber App::snipTaken(std::shared_ptr<const Image> picture, const Rect& where) {
    const SnipNumber snip = shown_ = next_++;
    const files::Moment taken = files::Moment::now();
    const std::wstring stem = names_.next(FileKind::Snip, taken.wall);
    known_[snip] = {.taken = taken.fileTime, .stem = stem, .place = where};
    notCopied_.reset();
    latestPicture_ = picture;
    const auto job = saving_.snipTaken(snip);
    // The person sees it first. Everything else happens elsewhere meanwhile, or right after.
    refreshCard(picture, where);
    if (clipboard_) {
        clipboard_->copy(snip, picture);
    }
    files_->add(snip, std::move(picture), stem, taken,
                job ? std::optional(job->folder) : std::nullopt);
    update();
    cleanUpDaily(taken.fileTime);
    return snip;
}

// The app may run for weeks. This way it needs no clock of its own.
void App::cleanUpDaily(std::uint64_t now) {
    if (now - cleanedUp_ < files::Day) {
        return;
    }
    cleanedUp_ = now;
    std::vector<std::wstring> needed{clipboard_ ? clipboard_->file() : std::wstring{}};
    for (const auto& [snip, known] : known_) {
        if (pins_.find(snip)) {
            needed.push_back(known.ownFile);  // someone may still want to draw on it
        }
    }
    files_->cleanUp(false, std::move(needed));
}

SnipNumber App::gifTaken(std::uint64_t recording, std::wstring file, std::shared_ptr<const Image> still, const Rect& where) {
    const SnipNumber snip = shown_ = next_++;
    const files::Moment taken = files::Moment::now();
    const std::wstring stem = names_.next(FileKind::Gif, taken.wall);
    known_[snip] = {.recording = recording, .stem = stem, .place = where, .mustCopy = true};
    latestPicture_ = still;
    const auto job = saving_.snipTaken(snip);
    refreshCard(std::move(still), where);
    files_->addFile(snip, recording, std::move(file), stem, taken,
                    job ? std::optional(job->folder) : std::nullopt);
    update();
    return snip;
}

// ---- what became of it. All of these come from other threads, through the inbox

files::SnipFiles::Events App::fileEvents() {
    return {.kept = [this](SnipNumber snip, const std::wstring& file) { inbox_.add([this, snip, file] { kept(snip, file); }); },
            .notKept =
                [this](SnipNumber snip, SaveFailure) {
                    inbox_.add([this, snip] {
                        toDraw_.reset();
                        if (clipboard_) {
                            clipboard_->noFile(snip);
                        }
                    });
                },
            .saved = [this](SnipNumber snip,
                            const SavedFile& where) { inbox_.add([this, snip, where] { saved(snip, where); }); },
            .failed = [this](SnipNumber snip, SaveFailure why) { inbox_.add([this, snip, why] { failed(snip, why); }); }};
}

void App::kept(SnipNumber snip, const std::wstring& ownFile) {
    Known& known = known_[snip];
    known.ownFile = ownFile;
    if (!known.isCopyOnly) {
        known.unchangedFile = ownFile;
    }
    if (known.isDrawnOn) {
        const bool isOnClipboard = known.mustCopy || (clipboard_ && clipboard_->holds() == snip);
        const auto picture = pictureOf(snip);
        known.isDrawnOn = false;
        if (snip == shown_ && picture) {
            latestPicture_ = picture;
            if (preview_.isVisible()) {
                refreshCard(picture, known.place);
            }
        }
        if (picture) {
            pins_.setPicture(snip, picture);
        }
        if (clipboard_ && isOnClipboard && picture) {
            clipboard_->copy(snip, picture);
            clipboard_->fileReady(snip, ownFile);
        }
    } else if (clipboard_) {
        if (known.recording == 0) {
            clipboard_->fileReady(snip, ownFile);
        } else if (known.mustCopy || clipboard_->holds() == snip) {
            // A new version takes the place of the old one there, but never that of anything newer.
            clipboard_->copyFile(snip, ownFile);
        }
    }
    known.mustCopy = false;
    if (known.isCopyOnly) {
        answer(known, {.what = What::GifCopied});
        known.isCopyOnly = false;
    }
    if (toDraw_ == snip) {
        draw(snip);
    }
}

void App::saved(SnipNumber snip, const SavedFile& where) {
    Known& known = known_[snip];
    known.saved = where;
    saving_.saved(snip);
    answer(known, {.what = What::GifSaved});
    update();
}

void App::failed(SnipNumber snip, SaveFailure why) {
    Known& known = known_[snip];
    if (!known.isCopyOnly) {
        saving_.failed(snip, why);
    }
    answer(known, {.what = What::GifNotSaved, .why = why});
    known.isCopyOnly = false;
    update();
}

void App::copied(SnipNumber snip, bool worked) {
    if (!worked && snip == shown_) {
        notCopied_ = snip;
        saving_.copied(false);
        update();
    }
}

void App::copyAgain(SnipNumber snip) {
    if (!clipboard_) {
        return;
    }
    const Known& known = known_[snip];
    const auto picture = known.recording == 0 ? pictureOf(snip) : nullptr;
    if (picture) {
        clipboard_->copy(snip, picture);
        if (!known.ownFile.empty()) {
            clipboard_->fileReady(snip, known.ownFile);  // or it comes with kept()
        }
    } else if (!known.ownFile.empty()) {
        clipboard_->copyFile(snip, known.ownFile);
    }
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
            if (message.recording == 0 || message.file.empty()) {
                return false;
            }
            inbox_.add([this, message, from] { saveFromEditor(message, from); });
            return true;
        case What::CopyGif:
            if (message.recording == 0) {
                return false;
            }
            inbox_.add([this, message, from] { copyFromEditor(message, from); });
            return true;
        case What::GifNotSaved:
            inbox_.add([this, message, from] {
                addTrouble({.recording = message.recording, .isSnip = message.isSnip, .editor = from, .why = message.why});
            });
            return true;
        default: return false;  // these are for the editor
    }
}

SnipNumber App::numberFor(const link::Message& message) {
    // The newest, if it was handed over more than once.
    const auto found = std::ranges::find_if(known_.rbegin(), known_.rend(), [&](const auto& known) {
        return (message.isSnip ? known.second.taken : known.second.recording) == message.recording;
    });
    if (found != known_.rend()) {
        return found->first;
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

void App::saveFromEditor(const link::Message& message, HWND from) {
    const SnipNumber snip = numberFor(message);
    Known& known = known_[snip];
    ask(known, from);
    known.isDrawnOn = message.isSnip;
    // What we know counts more than what the editor was told, since it may have been moved.
    const SavedFile before = known.saved.place.empty() ? message.saved : known.saved;
    const files::Moment now = files::Moment::now();
    if (!before.place.empty()) {
        saving_.saveAgain(snip, folderAt(folderOf(before.place)));
        files_->saveAgain(snip, known.recording, message.file, before, now);
        update();
        return;
    }
    // It was never saved, so this is the same as Save on the card.
    const SaveJob job = saving_.saveOnce(snip);
    if (snip != shown_) {
        shown_ = snip;
        latestPicture_.reset();
    }
    files_->addFile(snip, known.recording, message.file, stemFor(known, now), now, job.folder);
    update();
}

void App::copyFromEditor(const link::Message& message, HWND from) {
    const SnipNumber snip = numberFor(message);
    Known& known = known_[snip];
    ask(known, from);
    if (message.file.empty() && files::stampOf(known.unchangedFile) != 0) {
        // It is as it was recorded or saved, and we have that.
        known.ownFile = known.unchangedFile;
        copyAgain(snip);
        answer(known, {.what = What::GifCopied});
        return;
    }
    known.isCopyOnly = true;
    known.mustCopy = true;
    known.isDrawnOn = message.isSnip;
    if (message.file.empty()) {
        files_->keepCopy(snip, known.recording, message.saved);
    } else {
        const files::Moment now = files::Moment::now();
        files_->addFile(snip, known.recording, message.file, stemFor(known, now), now, std::nullopt);
    }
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
        const bool isOver = message.what != What::GifNotSaved || known.isCopyOnly;
        if (isOver && --known.asked <= 0) {
            known.editor = nullptr;
        }
        (void)link_->send(editor, message);  // it may have ended, which is its own affair
    }
}

// ---- drawing on a snip

void App::draw(SnipNumber snip) {
    const Known& known = known_[snip];
    if (known.ownFile.empty()) {
        toDraw_ = snip;  // it is still being written, which is over in a moment
        return;
    }
    toDraw_.reset();
    doors_.draw({.taken = known.taken, .file = known.ownFile, .saved = known.saved});
}

void App::pin(SnipNumber snip) {
    const Known& known = known_[snip];
    const auto picture = known.recording != 0 && snip == shown_ ? latestPicture_ : pictureOf(snip);
    if (!picture) {
        return;  // it is neither here nor on disk, which only a full disk can bring about
    }
    Rect where = known.place;
    if (where.empty()) {
        // From before the app was started again. Nobody knows where it was, so it goes to the middle.
        const int width = static_cast<int>(picture->width());
        const int height = static_cast<int>(picture->height());
        const int left = std::max(0, (GetSystemMetrics(SM_CXSCREEN) - width) / 2);
        const int top = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - height) / 2);
        where = {left, top, left + width, top + height};
    }
    pins_.add(snip, picture, where, known.stem);
}

void App::openPinMenu(SnipNumber snip, POINT at) {
    using Do = PinItem::Do;
    const ui::PinWindow* const window = pins_.find(snip);
    if (!window) {
        return;
    }
    const auto items = pinMenu(known_[snip].recording == 0, window->shape().isRealSize(), pins_.count());
    const auto chosen = doors_.showMenu(at, linesOf(items));
    if (!chosen) {
        return;
    }
    switch (items[*chosen].what) {
        case Do::Copy: copyAgain(snip); return;
        case Do::Draw: draw(snip); return;
        case Do::ActualSize: pins_.toRealSize(snip); return;
        // Not at once, because this comes from inside a message to the pin.
        case Do::Close: inbox_.add([this, snip] { pins_.close(snip); }); return;
        default: inbox_.add([this] { pins_.closeAll(); }); return;
    }
}

// Mostly there already. Of an older one, or one that was drawn on, there is only the file.
std::shared_ptr<const Image> App::pictureOf(SnipNumber snip) const {
    const auto known = known_.find(snip);
    if (known == known_.end() || known->second.recording != 0) {
        return nullptr;
    }
    if (const auto* const pin = pins_.find(snip); pin && !known->second.isDrawnOn) {
        return pin->picture();
    }
    if (snip == shown_ && latestPicture_ && !known->second.isDrawnOn) {
        return latestPicture_;
    }
    const auto bytes = files::readWhole(known->second.ownFile);
    auto picture = bytes ? files::fromPng(*bytes) : std::nullopt;
    return picture ? std::make_shared<const Image>(std::move(*picture)) : nullptr;
}

void App::editorEnded(std::uint64_t recording, bool crashed, bool wasSnip) {
    if (crashed) {
        addTrouble({.recording = recording, .isSnip = wasSnip, .editor = nullptr, .why = {}});
    }
}

// Two editors can be in trouble at once, and neither may lose its changes without a word.
void App::addTrouble(const EditorTrouble& trouble) {
    const auto known = std::ranges::find_if(troubles_, [&](const EditorTrouble& each) {
        return each.recording == trouble.recording && each.isSnip == trouble.isSnip;
    });
    if (known != troubles_.end()) {
        *known = trouble;
    } else {
        troubles_.push_back(trouble);
    }
    update();
}

// ---- the preview

std::optional<Card> App::card() const {
    if (!troubles_.empty()) {
        // Only an editor that is still there can go on with the changes.
        const EditorTrouble& trouble = troubles_.front();
        const bool isThere = trouble.editor && IsWindow(trouble.editor);
        return changesNotSavedCard(isThere ? std::optional(trouble.why) : std::nullopt, trouble.isSnip);
    }
    auto card = saving_.card();
    if (card) {
        keepWantedButtons(*card, settings_);
        if (const auto known = known_.find(shown_); known != known_.end() && known->second.recording != 0) {
            // A GIF is edited, not drawn on.
            for (Card::Offer& offer : card->offers) {
                if (offer.button == Button::Draw) {
                    offer.words = text(Text::EditGif);
                }
            }
        }
    }
    return card;
}

// Everything that depends on what was just done. Each of them knows if nothing is new to it.
void App::update() {
    keepFolders();
    refreshCard();
    refreshTray();
}

void App::refreshCard(std::shared_ptr<const Image> picture, const Rect& where) {
    if (auto card = this->card()) {
        preview_.show(std::move(*card), std::move(picture), where);
    } else {
        preview_.hide();
    }
}

void App::showLook() {
    preview_.setLook(look_.look(), lookOf(settings_) == Look::LikeWindows);
    pins_.setLook(look_.look());
    pins_.setOnEveryDesktop(settings_.pinOnEveryDesktop);
}

void App::pressed(Button button) {
    switch (button) {
        case Button::StopSaving: saving_.choose(std::nullopt); break;
        case Button::Undo: saving_.undoStop(); break;
        case Button::SaveTo: saveLast(); return;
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
                const std::uint64_t recording = known->second.recording;
                recording != 0 ? doors_.openEditor(recording) : draw(shown_);
            }
            return;
        case Button::Move: {
            const SnipNumber snip = shown_;  // another may be taken while the folder is chosen
            if (const auto folder = pickFolder()) {
                files_->move(snip, *folder);
                saving_.moved(snip, *folder);
            }
            break;
        }
        default: return;
    }
    update();
}

void App::cardClosed() {
    if (!troubles_.empty()) {
        // Closing this card drops the changes. No other card ever ends an editor.
        const EditorTrouble trouble = troubles_.front();
        troubles_.pop_front();
        if (trouble.editor) {
            (void)link_->send(trouble.editor,
                              {.what = What::EndEditor, .recording = trouble.recording, .isSnip = trouble.isSnip});
        }
    } else {
        saving_.cardClosed();
        notCopied_.reset();
    }
    update();  // something may have been hidden behind it
}

void App::openMenu(POINT at) {
    using Do = PreviewItem::Do;
    const SnipNumber snip = shown_;  // another may be taken while the menu is open
    const auto known = known_.find(snip);
    const bool hasSnip = troubles_.empty() && known != known_.end();
    const auto items = previewMenu(hasSnip, hasSnip && !known->second.saved.place.empty());
    const auto chosen = doors_.showMenu(at, linesOf(items));
    if (!chosen) {
        return;
    }
    switch (items[*chosen].what) {
        case Do::OpenFolder: doors_.openFolder(folderOf(known_[snip].saved.place)); return;
        case Do::Copy: copyAgain(snip); return;
        case Do::Delete: remove(snip); return;
        default: doors_.openSettings(); return;
    }
}

void App::dragOut() {
    if (const auto known = known_.find(shown_); known != known_.end() && !known->second.ownFile.empty()) {
        doors_.dragOut(known->second.ownFile);
    }
}

void App::remove(SnipNumber snip) {
    const std::wstring place = known_[snip].saved.place;
    if (doors_.recycle(place) && known_[snip].saved.place == place) {
        known_[snip].saved = {};
        files_->forgetSaved(snip);
        if (snip == shown_) {
            saving_.cardClosed();  // there is nothing left that the card could say or do
            update();
        }
    }
}

// ---- folders

std::optional<Folder> App::pickFolder() {
    // Everything goes on while the window for it is open, also a second click on the same button.
    if (std::exchange(isPicking_, true)) {
        return std::nullopt;
    }
    const auto folder = doors_.pickFolder();
    isPicking_ = false;
    return folder;
}

void App::chooseFolder(std::optional<Folder> folder) {
    saving_.choose(std::move(folder));
    update();
}

void App::chooseNumber(int number) {
    if (number == 0) {
        chooseFolder(std::nullopt);
    } else if (number <= static_cast<int>(FolderSettings::Most)) {
        // A number without a folder does nothing, so a slip never changes where snips go.
        if (const std::wstring& path = folders_.numbered[static_cast<std::size_t>(number) - 1]; !path.empty()) {
            chooseFolder(folderAt(path));
        }
    }
}

void App::saveLast() {
    if (const auto job = saving_.saveLast()) {
        save({*job});
        update();
    }
}

void App::pinLast() {
    // While an area is chosen, a pin would lie on top of everything that can be chosen.
    if (!isSnipping_ && known_.contains(shown_)) {
        pin(shown_);
    }
}

void App::setSnipping(bool snipping) {
    isSnipping_ = snipping;
    preview_.setSnipping(snipping);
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
    store_.saveFolders(now, folders_);
    folders_ = std::move(now);
}

// ---- settings, Windows' look, and the person coming and going

void App::readSettingsAgain() {
    store_.watch().listenAgain();
    const bool wasInExplorer = settings_.explorerMenu;
    settings_ = store_.load();
    if (settings_.explorerMenu != wasInExplorer) {
        doors_.showInExplorer(settings_.explorerMenu);
    }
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
}

void App::readLookAgain() {
    if (look_.readAgain()) {
        showLook();
        refreshTray();
    }
}

void App::setAway(bool away) {
    preview_.setAway(away);
    if (away) {
        return;
    }
    doors_.useShortcuts(settings_);  // the app that had one may be gone
    // A drive may be back, and Windows lets nobody have the clipboard while the PC is locked.
    save(saving_.tryAgain());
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
    state.waiting = saving_.waiting();
    return state;
}

void App::refreshTray() {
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
        case Do::ShowWaiting:
            saving_.showWaiting();
            refreshCard();
            return;
        case Do::NewSnip: doors_.startSnip(); return;
        case Do::ClipboardOnly: chooseFolder(std::nullopt); return;
        case Do::Folder: chooseNumber(item.number > 0 ? item.number : 10); return;  // without one it is in use already
        case Do::ChooseFolder:
            if (const auto folder = pickFolder()) {
                chooseFolder(*folder);
            }
            return;
        case Do::Settings: doors_.openSettings(); return;
        case Do::Exit: doors_.end(); return;
        default: return;
    }
}

}  // namespace snip::app
