#include "app/App.h"

#include "core/PreviewMenu.h"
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
      look_(readWindowsLook()),
      lookWatch_(watchWindowsLook()),
      saving_(folders_.lastUsed.empty() ? places_.usualFolder : folderAt(folders_.lastUsed)),
      preview_({.pressed = [this](Button button) { pressed(button); },
                .clicked =
                    [this] {
                        if (next_ > 1) {
                            doors_.draw(next_ - 1);
                        }
                    },
                .draggedOut =
                    [this] {
                        if (const std::wstring& file = known_[next_ - 1].ownFile; !file.empty()) {
                            doors_.dragOut(file);
                        }
                    },
                .menuWanted = [this](POINT at) { openMenu(at); },
                .closed = [this] { cardClosed(); }},
               {.unseen = places_.isTest}) {
    if (!places_.isTest) {
        clipboard_ = std::make_unique<clipboard::Clipboard>(
            [this](SnipNumber snip, bool worked) { inbox_.add([this, snip, worked] { copied(snip, worked); }); });
        tray_ = std::make_unique<TrayIcon>([this] { return trayMenu(trayState()); },
                                           [this](const TrayItem& item) { trayChosen(item); });
    }
    files_ = std::make_unique<files::SnipFiles>(places_.ownFolder, fileEvents());
    next_ = files_->firstFreeNumber();
    // What was still waiting when the app ended, or crashed, is tried again at once.
    for (const auto& left : files_->leftFromBefore()) {
        known_[left.snip] = {.recording = left.recording, .ownFile = left.ownFile};
        saving_.goOn({.snip = left.snip, .folder = left.folder});
        files_->save({.snip = left.snip, .folder = left.folder});
    }
    if (!folders_.chosen.empty()) {
        saving_.choose(folderAt(folders_.chosen));
    }
    files_->cleanUp(!settings_.keepSnipsForADay, {});
    preview_.setLook(look_, lookOf(settings_) == Look::LikeWindows);
    link_ = std::make_unique<link::Link>(
        link::Role::App, [this](const link::Message& message, HWND from) { return heard(message, from); }, places_.apart);
    refreshTray();
    doors_.showInExplorer(settings_.explorerMenu);
}

App::~App() {
    link_.reset();
    files_.reset();
}

void App::run() {
    while (step(INFINITE)) {
    }
}

bool App::step(DWORD longestWaitMs) {
    if (isClosed_) {
        return false;
    }
    const HANDLE changes[] = {store_.watch().changed(), lookWatch_.changed()};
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
    const SnipNumber snip = next_++;
    const files::Moment taken = files::Moment::now();
    known_[snip] = {};
    notCopied_.reset();
    latestPicture_ = picture;
    const auto job = saving_.snipTaken(snip);
    // The person sees it first. Everything else happens elsewhere meanwhile.
    refreshCard(picture, where);
    if (clipboard_) {
        clipboard_->copy(snip, picture);
    }
    files_->add(snip, std::move(picture), names_.next(FileKind::Snip, taken.wall), taken,
                job ? std::optional(job->folder) : std::nullopt);
    if (job) {
        keepFolders();
    }
    return snip;
}

SnipNumber App::gifTaken(std::uint64_t recording, std::wstring file, std::shared_ptr<const Image> still, const Rect& where) {
    const SnipNumber snip = next_++;
    const files::Moment taken = files::Moment::now();
    known_[snip] = {.recording = recording, .mustCopy = true};
    const auto job = saving_.snipTaken(snip);
    refreshCard(std::move(still), where);
    files_->addFile(snip, recording, std::move(file), names_.next(FileKind::Gif, taken.wall), taken,
                    job ? std::optional(job->folder) : std::nullopt);
    if (job) {
        keepFolders();
    }
    return snip;
}

// ---- what became of it. All of these come from other threads, through the inbox

files::SnipFiles::Events App::fileEvents() {
    return {.kept = [this](SnipNumber snip, const std::wstring& file) { inbox_.add([this, snip, file] { kept(snip, file); }); },
            .notKept =
                [this](SnipNumber snip, SaveFailure) {
                    inbox_.add([this, snip] {
                        if (clipboard_) {
                            clipboard_->noFile(snip);
                        }
                    });
                },
            .saved = [this](SnipNumber snip,
                            const link::Message::Saved& where) { inbox_.add([this, snip, where] { saved(snip, where); }); },
            .failed = [this](SnipNumber snip, SaveFailure why) { inbox_.add([this, snip, why] { failed(snip, why); }); }};
}

void App::kept(SnipNumber snip, const std::wstring& ownFile) {
    Known& known = known_[snip];
    known.ownFile = ownFile;
    if (clipboard_) {
        if (known.recording == 0) {
            clipboard_->fileReady(snip, ownFile);
        } else if (known.mustCopy || clipboard_->holds() == snip) {
            // A new version takes the place of the old one there, but never that of anything newer.
            clipboard_->copyFile(snip, ownFile);
        }
    }
    known.mustCopy = false;
    if (known.isCopyOnly) {
        known.isCopyOnly = false;
        answer(known, {.what = What::GifCopied, .recording = known.recording, .saved = known.saved});
    }
}

void App::saved(SnipNumber snip, const link::Message::Saved& where) {
    Known& known = known_[snip];
    known.saved = where;
    saving_.saved(snip);
    answer(known, {.what = What::GifSaved, .recording = known.recording, .saved = where});
    refreshCard();
    refreshTray();
}

void App::failed(SnipNumber snip, SaveFailure why) {
    Known& known = known_[snip];
    if (known.isCopyOnly) {
        known.isCopyOnly = false;
    } else {
        saving_.failed(snip, why);
    }
    answer(known, {.what = What::GifNotSaved, .recording = known.recording, .why = why, .saved = known.saved});
    refreshCard();
    refreshTray();
}

void App::copied(SnipNumber snip, bool worked) {
    if (!worked && snip + 1 == next_) {
        notCopied_ = snip;
        refreshCard();
    }
}

void App::copyAgain(SnipNumber snip) {
    if (!clipboard_) {
        return;
    }
    const Known& known = known_[snip];
    // The picture itself is only kept of the newest one. Of any other there is the file.
    if (known.recording == 0 && snip == next_ - 1 && latestPicture_) {
        clipboard_->copy(snip, latestPicture_);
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
                trouble_ = {.recording = message.recording, .editor = from, .why = message.why};
                refreshCard();
            });
            return true;
        default: return false;  // these are for the editor
    }
}

SnipNumber App::numberFor(std::uint64_t recording) {
    // The newest, if it was handed over more than once.
    const auto found = std::ranges::find_if(known_.rbegin(), known_.rend(),
                                            [&](const auto& known) { return known.second.recording == recording; });
    if (found != known_.rend()) {
        return found->first;
    }
    const SnipNumber snip = next_++;
    known_[snip].recording = recording;
    return snip;
}

void App::saveFromEditor(const link::Message& message, HWND from) {
    const SnipNumber snip = numberFor(message.recording);
    Known& known = known_[snip];
    known.editor = from;
    // What we know counts more than what the editor was told, since it may have been moved.
    const link::Message::Saved before = known.saved.place.empty() ? message.saved : known.saved;
    const files::Moment now = files::Moment::now();
    if (!before.place.empty()) {
        files_->saveAgain(snip, message.recording, message.file, before, now);
        return;
    }
    // It was never saved, so this is the same as Save on the card.
    const SaveJob job = saving_.saveOnce(snip);
    makeUsualFolder(job.folder);
    files_->addFile(snip, message.recording, message.file, names_.next(FileKind::Gif, now.wall), now, job.folder);
    keepFolders();
    refreshCard();
}

void App::copyFromEditor(const link::Message& message, HWND from) {
    const SnipNumber snip = numberFor(message.recording);
    Known& known = known_[snip];
    known.editor = from;
    if (message.file.empty() && !known.ownFile.empty()) {
        // It is unchanged, and we have it.
        if (clipboard_) {
            clipboard_->copyFile(snip, known.ownFile);
        }
        answer(known, {.what = What::GifCopied, .recording = message.recording, .saved = known.saved});
        return;
    }
    known.isCopyOnly = true;
    known.mustCopy = true;
    if (message.file.empty()) {
        files_->keepCopy(snip, message.recording, message.saved);
    } else {
        const files::Moment now = files::Moment::now();
        files_->addFile(snip, message.recording, message.file, names_.next(FileKind::Gif, now.wall), now, std::nullopt);
    }
}

void App::answer(Known& known, link::Message message) {
    if (HWND const editor = std::exchange(known.editor, nullptr)) {
        (void)link_->send(editor, message);  // it may have ended, which is its own affair
    }
}

void App::editorEnded(std::uint64_t recording, bool crashed) {
    if (crashed) {
        trouble_ = {.recording = recording, .editor = nullptr, .why = {}};
        refreshCard();
    }
}

// ---- the preview

std::optional<Card> App::card() const {
    std::optional<Card> card;
    if (trouble_) {
        // Only an editor that is still there can go on with the changes.
        const bool isThere = trouble_->editor && IsWindow(trouble_->editor);
        card = Card{.lines = {std::wstring(text(Text::ChangesNotSaved))}, .staysOpen = true};
        if (isThere) {
            card->lines.push_back(reasonOf(trouble_->why, {}));
            card->offers.push_back(
                {.button = Button::EditAgain, .words = std::wstring(text(Text::EditGif)), .aboutSaving = true});
        } else {
            card->lines.emplace_back(text(Text::GifAsBefore));
        }
        return card;
    }
    card = saving_.card();
    if (card && notCopied_ && !saving_.chosen() && !card->lines.empty()) {
        card->lines.front() = text(Text::CouldNotCopy);
    }
    if (card) {
        keepWantedButtons(*card, settings_);
    }
    return card;
}

void App::refreshCard(std::shared_ptr<const Image> picture, const Rect& where) {
    auto card = this->card();
    if (!card) {
        shownLines_.clear();
        preview_.hide();
        return;
    }
    // Its time starts again only if there is something new to read or to see.
    if (picture || card->lines != shownLines_ || !preview_.isVisible()) {
        shownLines_ = card->lines;
        preview_.show(std::move(*card), std::move(picture), where);
    }
}

void App::pressed(Button button) {
    switch (button) {
        case Button::StopSaving: chooseFolder(std::nullopt); return;
        case Button::Undo:
            saving_.undoStop();
            keepFolders();
            break;
        case Button::SaveTo: saveLast(); return;
        case Button::SaveTheseToo: save(saving_.saveTheseToo()); break;
        case Button::ChooseFolder:
            if (const auto folder = pickFolder()) {
                save(saving_.chooseForWaiting(*folder));
                keepFolders();
            }
            break;
        case Button::OpenFolder: doors_.openFolder(saving_.lastUsed().path); return;
        case Button::EditAgain:
            if (trouble_) {
                link::Link::letComeForward(trouble_->editor);
                if (link_->send(trouble_->editor, {.what = What::ShowEditor, .recording = trouble_->recording})) {
                    trouble_.reset();  // it is in the person's hands again
                } else {
                    trouble_->editor = nullptr;
                }
            }
            break;
        case Button::Pin: doors_.pin(next_ - 1); return;
        case Button::Draw: {
            const Known& known = known_[next_ - 1];
            known.recording != 0 ? doors_.openEditor(known.recording) : doors_.draw(next_ - 1);
            return;
        }
        case Button::Move: {
            const SnipNumber snip = next_ - 1;  // another may be taken while the folder is chosen
            if (const auto folder = pickFolder()) {
                files_->move(snip, *folder);
                saving_.moved(snip, *folder);
                keepFolders();
            }
            break;
        }
        default: return;
    }
    refreshCard();
    refreshTray();
}

void App::cardClosed() {
    if (trouble_) {
        // Closing this card drops the changes. No other card ever ends an editor.
        if (trouble_->editor) {
            (void)link_->send(trouble_->editor, {.what = What::EndEditor, .recording = trouble_->recording});
        }
        trouble_.reset();
    } else {
        saving_.cardClosed();
        notCopied_.reset();
    }
    forgetCard();
}

void App::forgetCard() {
    shownLines_.clear();
    refreshCard();  // something may have been hidden behind it
    refreshTray();
}

void App::openMenu(POINT at) {
    using Do = PreviewItem::Do;
    const SnipNumber snip = next_ - 1;  // another may be taken while the menu is open
    const auto known = known_.find(snip);
    const bool hasSnip = !trouble_ && known != known_.end();
    const auto items = previewMenu(hasSnip, hasSnip && !known->second.saved.place.empty());
    const auto chosen = doors_.showMenu(at, linesOf(items));
    if (!chosen) {
        return;
    }
    switch (items[*chosen].what) {
        case Do::OpenFolder: {
            const std::wstring& place = known_[snip].saved.place;
            doors_.openFolder(place.substr(0, place.rfind(L'\\') + 1));
            return;
        }
        case Do::Copy: copyAgain(snip); return;
        case Do::Delete: remove(snip); return;
        default: doors_.openSettings(); return;
    }
}

void App::remove(SnipNumber snip) {
    const std::wstring place = known_[snip].saved.place;
    if (doors_.recycle(place) && known_[snip].saved.place == place) {
        known_[snip].saved = {};
        if (snip == next_ - 1) {
            // There is nothing left that the card could say or do.
            saving_.cardClosed();
            forgetCard();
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

void App::makeUsualFolder(const Folder& folder) const noexcept {
    // Windows makes this one with its first screenshot, so it may not be there yet. Any other
    // folder that is missing was moved or deleted by someone.
    if (folder.path == places_.usualFolder.path) {
        CreateDirectoryW(folder.path.c_str(), nullptr);
    }
}

Folder App::folderAt(const std::wstring& path) const {
    return {.path = path, .name = folderName(path)};
}

void App::chooseFolder(std::optional<Folder> folder) {
    saving_.choose(std::move(folder));
    keepFolders();
    refreshCard();
    refreshTray();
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
        keepFolders();
        refreshCard();
    }
}

void App::save(const std::vector<SaveJob>& jobs) {
    for (const SaveJob& job : jobs) {
        makeUsualFolder(job.folder);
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
    const FolderSettings now = store_.loadFolders();
    const bool isOther = now.chosen != folders_.chosen;
    folders_ = now;
    if (isOther) {
        saving_.choose(now.chosen.empty() ? std::nullopt : std::optional(folderAt(now.chosen)));
    }
    preview_.setLook(look_, lookOf(settings_) == Look::LikeWindows);
    refreshCard();
    refreshTray();
}

void App::readLookAgain() {
    lookWatch_.listenAgain();
    const WindowsLook now = readWindowsLook();
    if (now != look_) {
        look_ = now;
        preview_.setLook(look_, lookOf(settings_) == Look::LikeWindows);
        refreshTray();
    }
}

void App::setAway(bool away) {
    preview_.setAway(away);
    if (away) {
        return;
    }
    // A drive may be back, and Windows lets nobody have the clipboard while the PC is locked.
    for (const Folder& folder : saving_.waitedFor()) {
        save(saving_.tryAgain(folder));
    }
    if (const auto snip = std::exchange(notCopied_, std::nullopt)) {
        copyAgain(*snip);
        refreshCard();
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
        tray_->show(look_, state.chosen.has_value(), trayTip(state));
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
