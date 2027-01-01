#pragma once

#include "app/Inbox.h"
#include "app/Menu.h"
#include "app/NewSnips.h"
#include "app/Pins.h"
#include "app/SmallPictures.h"
#include "app/TrayIcon.h"
#include "clipboard/Board.h"
#include "core/FileNames.h"
#include "core/Hints.h"
#include "core/RecentSnips.h"
#include "core/Saving.h"
#include "core/Settings.h"
#include "core/SnipMenu.h"
#include "core/StartOrder.h"
#include "files/SnipFiles.h"
#include "link/Link.h"
#include "settings/SettingsStore.h"
#include "ui/PreviewWindow.h"
#include "text/Text.h"
#include "win/Alarm.h"
#include "win/Clock.h"
#include "win/WindowsLook.h"
#include "win/Worker.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace snip::app {

// What a snip or a finished GIF goes through once it is taken: preview, clipboard, folder, and
// everything the person does with it afterwards. All of it happens on the thread that makes this.
class App {
public:
    // Whatever opens something. The program gives the real ones, and a test its own.
    struct Doors {
        std::function<std::optional<Folder>()> pickFolder;
        // A place for one snip or GIF, see choosePlace().
        std::function<std::optional<std::wstring>(FileKind kind, const std::wstring& place, const std::wstring& stem)> pickPlace;
        // Starts the process that hands a picture to other programs, see app/Giving.h. False if it can't.
        std::function<bool(const StartOrder::Give& give)> give;
        std::function<void(const std::wstring& path)> openFolder;
        std::function<bool(const std::wstring& path)> recycle;  // false if the file is still there
        std::function<void(const std::wstring& path, const Image& picture)> dragOut;
        std::function<std::optional<std::size_t>(POINT at, const std::vector<MenuLine>& lines)> showMenu;
        std::function<void(bool shown)> showInExplorer;
        std::function<void(const Settings& settings)> useShortcuts;
        // Settings, folders or Windows' look are different now, for whoever shows them.
        std::function<void()> changed;
        std::function<void()> openSettings;
        std::function<void()> play;
        std::function<void()> startSnip;
        std::function<void(const StartOrder::Snip& snip)> draw;
        std::function<void()> end;
        // Windows' text reader. The second one is called on a thread that may wait.
        std::function<bool()> canRead;
        std::function<std::wstring(const Image& picture)> textIn;
        // The clipboard. It tells `copied` what became of each copy, from any thread.
        using Copied = std::function<void(SnipNumber snip, bool worked)>;
        std::function<std::unique_ptr<clipboard::Board>(Copied copied)> makeClipboard;
        // The recorder, which knows its recordings by numbers of its own.
        struct Recorder {
            std::function<bool(std::uint64_t recording)> canEdit;
            std::function<void(std::uint64_t recording, const SavedFile& saved)> openEditor;
            // The same for one that it can't edit any more, from the GIF itself.
            std::function<void(std::uint64_t recording, const StartOrder::Gif& gif)> openFile;
            // Takes what the editor has made of it. To be called once the GIF of it is safe, or never.
            std::function<std::function<void()>(std::uint64_t recording, HWND editor, const link::Message::Edited& edited)>
                takeEdited;
            // Whether something is hidden in the GIF that is saved now. Then what was recorded goes with
            // its editor, and a later one opens the GIF itself.
            std::function<void(std::uint64_t recording, bool hides)> setHides;
            // Nothing needs it any more, and then a card does again. False if it is gone.
            std::function<void(std::uint64_t recording)> release;
            std::function<bool(std::uint64_t recording)> keep;
            // How much of the disk its unedited pictures take, and how much is free there.
            std::function<std::uint64_t(std::uint64_t recording)> bytesOf;
            std::function<std::uint64_t()> freeBytes;
            std::function<void(std::uint64_t recording)> undoCancel;
            std::function<void(std::uint64_t recording)> forgetCanceled;
            std::function<std::vector<TrayItem>()> trayLines;
            std::function<void(int line)> trayChosen;
        } recorder;
    };
    struct Places {
        std::wstring ownFolder;
        std::wstring registry = L"Software\\Snipping";
        Folder usualFolder;          // for Save when no folder was ever used
        std::wstring apart;          // keeps the messages of a test away from a running app
        bool isTest = false;         // nothing reaches the screen or the clipboard
        files::WriteNew write = files::writeNew;  // for tests, in which a folder can be slow
    };

    App(Places places, Doors doors);
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // Until close().
    void run();
    // Handles what has come in, and waits if there is nothing. False once it is closed.
    bool step(DWORD longestWaitMs);
    void close() noexcept { isClosed_ = true; }
    // As close(), for when the process may be over at any moment.
    void finish();
    // After finish(), if another process goes on in its place. Nothing else can be done with it then.
    void letGo();
    // From any thread: does this on the thread of the app.
    void later(std::function<void()> work) { inbox_.add(std::move(work)); }
    // What came that way, without going back to step() for it. For when there is no time left.
    void doWaiting() { inbox_.empty(); }

    // The mouse was let go. `where` is the area on the desktop.
    // `isForbidden` if a window there doesn't allow it, so that it came out black. `isByTouch` if it was taken
    // with a finger or a pen.
    SnipNumber snipTaken(std::shared_ptr<const Image> picture, const Rect& where, bool isForbidden = false, bool isByTouch = false);

    // Both of the next two at once, for a GIF that is there already.
    SnipNumber gifTaken(std::uint64_t recording, const std::wstring& file, std::shared_ptr<const Image> still, const Rect& where) {
        const SnipNumber snip = gifStopped(recording, std::move(still), where);
        gifFinished(recording, file);
        return snip;
    }

    // ---- from the recorder
    // A recording is over, and its GIF is being finished. `still` is one picture of it, for the
    // preview. `note` says why it ended, if nobody asked it to.
    SnipNumber gifStopped(std::uint64_t recording, std::shared_ptr<const Image> still, const Rect& where, std::wstring note = {});
    // The file is closed and on the same disk as our own folder. From now on it is ours.
    void gifFinished(std::uint64_t recording, const std::wstring& file);
    // There is no GIF, whether it was stopped or never began.
    void gifFailed(std::uint64_t recording, const Card& card);
    void recordingCanceled(std::uint64_t recording, std::shared_ptr<const Image> still, const Rect& where);
    // A crash had left it.
    void gifFound(std::uint64_t recording, const std::wstring& file, std::shared_ptr<const Image> still, std::wstring note);
    void recorderChanged() { refreshTray(); }


    void chooseFolder(std::optional<Folder> folder);
    // One that was picked to be used from now on. It gets a number, so that it stays in the menus.
    void addFolder(const Folder& folder);
    void chooseOtherFolder() { chooseFolder(folderAt(folders_.other)); }  // the one without a number
    // 0 is the clipboard only. False if no folder has this number, and then nothing has changed.
    bool chooseNumber(int number);
    void saveLast();
    void showPanel(bool shown);  // as chosen while an area is, and it is remembered
    void pinLast();  // the snip or GIF that was taken, saved from its editor or brought back last
    // The newest ones of the last day, for a menu.
    [[nodiscard]] std::vector<RecentLine> recentLines();
    // Copies one of them and shows its card again.
    void bringBack(SnipNumber snip);
    // The last one that was taken before the app was started.
    [[nodiscard]] std::optional<Rect> areaBefore() const noexcept { return areaBefore_; }
    // Says something only if it doesn't work.
    void copyText(std::wstring words);
    void setSnipping(bool snipping);
    // It is closed now, but only until the time that the person chose in it is over.
    void snipComesLater() noexcept { newSnips_.comesLater(); }
    // An area for a recording was chosen. The card from before doesn't come back, unless somebody has
    // to see it.
    void recordingComes();
    // Where the bar of a recording is. An empty place once it is gone.
    void setRecordingBar(const Rect& place) { preview_.keepClearOf(place); }
    void setAway(bool away);
    void setScreenOff(bool isOff) { rest(Pins::Rest::ScreenIsOff, isOff); }
    // Its window is there now. The card about the same snip or GIF steps aside until it is closed.
    void editorOpened(std::uint64_t recording, bool isSnip);
    // The process of an editor is gone. One that ended by a fault has lost what was changed.
    void editorEnded(std::uint64_t recording, bool crashed, bool wasSnip = false);

    // ---- for someone new
    // The app has just been installed, so none of its hints was seen yet.
    void startHintsOver();
    // Shows the first of them, if it is wanted.
    [[nodiscard]] bool welcome();
    void hintShown(Hint hint, bool wasLong);
    // Whoever begins a snip before then may be offered a folder for all of them.
    [[nodiscard]] std::optional<Time> seriesUntil() const;

    [[nodiscard]] const Saving& saving() const noexcept { return saving_; }
    [[nodiscard]] const Settings& settings() const noexcept { return settings_; }
    [[nodiscard]] const WindowsLook& look() const noexcept { return look_.look(); }
    [[nodiscard]] std::optional<Card> card() const;
    [[nodiscard]] TrayState trayState() const;
    void trayChosen(const TrayItem& item);
    void pressed(Card::Button button);
    void cardClosed();
    void openMenu(POINT at);  // on the preview
    void dragOut();           // from the preview
    void openPinMenu(SnipNumber snip, POINT at);
    // Ctrl and a key, on a pin that has the keys. False if that does nothing.
    bool pressOnPin(SnipNumber snip, std::uint8_t key, bool isShift);
    [[nodiscard]] const Pins& pins() const noexcept { return pins_; }
    [[nodiscard]] const ui::PreviewWindow& preview() const noexcept { return preview_; }

private:
    struct Known;

    // ---- the menu of a snip or a GIF
    [[nodiscard]] SnipFacts factsOf(SnipNumber snip, bool isOnPin) const;
    [[nodiscard]] Folder folderToSave(bool isOnPin) const;
    // Whether Save would do something: it has no file, and isn't on its way to one.
    [[nodiscard]] bool canSave(SnipNumber snip, const Known& known) const;
    // The person's own folders, without the one where this is or is on its way to.
    [[nodiscard]] std::vector<Folder> foldersFor(const Known& known) const;
    void doFromMenu(SnipNumber snip, const SnipItem& item, const std::vector<Folder>& folders, bool isOnPin);
    void saveAs(SnipNumber snip);
    void move(SnipNumber snip, const Folder& folder);
    // To another program, through one of Windows' own windows. `window` is where it was asked for, at this moment.
    struct Gives {
        SnipNumber snip;
        StartOrder::Give::To to;
        HWND window;
        Time since;
    };
    void give(const Gives& wish);
    void couldNotGive(StartOrder::Give::To to);
    // A pin says nothing itself. What becomes of its snip is told on a card, over the one that is there.
    void showCardOf(SnipNumber snip);
    // The keys go back to whoever had them, unless the person has gone on elsewhere.
    [[nodiscard]] std::optional<std::size_t> showMenu(POINT at, const std::vector<MenuLine>& lines) const;

    // For one snip, from its card: out of the person's list, or in Windows' own window if that is empty.
    [[nodiscard]] std::optional<Folder> chooseForCard(Card::Button button, SnipNumber snip);
    void number(const Folder& folder);  // if it has none and one is free
    void playSound() const;  // unless that is switched off

    // What the clipboard, the files and the editor know a snip by.
    struct Known {
        std::uint64_t recording = 0;  // 0 for a snip
        std::uint64_t taken = 0;      // for a snip, the moment, which its drawing window knows it by
        std::wstring stem;            // its name without the ending
        std::wstring ownFile;
        // Our copy as it was taken or last saved. What an editor has only copied since is in ownFile.
        std::wstring unchangedFile;
        std::vector<std::wstring> versions;  // all of our copies there have been
        SavedFile saved;
        std::wstring movesTo;      // the folder it was sent to, until its file is there
        Rect place;                // where on the desktop it was snipped
        bool isByTouch = false;    // so nothing will point at its card
        // Of a GIF one picture. Here as long as a card or a shortcut may want it, see dropPictures().
        std::shared_ptr<const Image> picture;
        bool isAside = false;      // its card is, since its window for drawing or the GIF editor is open
        HWND editor = nullptr;     // waits to hear what became of it
        int asked = 0;             // how often it still waits for that
        // What it has handed over to be saved is here. Whatever becomes of the snip before that is about
        // the version before, which it must not take for its own.
        bool isChangeHere = false;
        bool mustCopy = false;     // goes on the clipboard as soon as our own copy is there
        // For each version that an editor has handed over without saving it, until it is here: whether it is for
        // a pin and not for the clipboard.
        std::deque<bool> forPins;
        bool isNotKept = false;    // there is no room for that
        bool isDeleted = false;    // by the person, from its card
        // Only for a GIF
        files::Moment stopped;
        std::uint32_t changesAtStop = 0;   // of the clipboard, to tell whether something newer is there
        // What an editor has sent, until that GIF is safe here.
        struct Change {
            std::function<void()> keepEdited;  // see Doors
            bool hides = false;
        };
        std::optional<Change> change;
        bool hides = false;  // something is hidden in our unchanged copy
        bool isReleased = false;
        bool isOpened = false;  // a file of the person's, and nothing that was taken here
        // Only for a snip, or one of those
        bool isDrawn = false;  // its window reads our own copy
    };
    // An editor whose window is closed couldn't write the GIF.
    struct EditorTrouble {
        std::uint64_t recording;
        bool isSnip;
        HWND editor;  // null once it is gone
        SaveFailure why;
        std::shared_ptr<const Image> picture = {};
        Rect where = {};
    };

    // What there is to say that isn't about a snip or a GIF we have, such as a recording that has become
    // none, or not yet.
    struct Notice {
        Card card;
        std::uint64_t canceled = 0;  // waits for Undo
        std::shared_ptr<const Image> picture;
        Rect where;
    };

    [[nodiscard]] files::SnipFiles::Events fileEvents();
    void kept(SnipNumber snip, const std::wstring& ownFile, files::SnipFiles::Version version);
    void showChanged(SnipNumber snip, const std::shared_ptr<const Image>& picture);
    void saved(SnipNumber snip, const SavedFile& where, const std::wstring& ownFile);
    void failed(SnipNumber snip, SaveFailure why);
    void refused(SnipNumber snip, SaveFailure why, files::SnipFiles::Version version);
    // For whom something goes on the clipboard. An editor waits to hear whether it worked.
    enum class CopyFor { Person, Editor };
    void copy(SnipNumber snip, const std::shared_ptr<const Image>& picture, CopyFor whom = CopyFor::Person);
    void copyFile(SnipNumber snip, const std::wstring& file, CopyFor whom = CopyFor::Person);
    void copied(SnipNumber snip, bool worked);
    void copyAgain(SnipNumber snip, CopyFor whom = CopyFor::Person);
    void remove(SnipNumber snip);
    [[nodiscard]] static std::uint64_t momentOf(const Known& known) noexcept;
    // Those of the last day that have a file, the newest first.
    [[nodiscard]] std::vector<SnipNumber> recent() const;
    [[nodiscard]] bool isRecent(SnipNumber snip, const Known& known, std::uint64_t now) const;
    void rememberRecent();
    void copyWords(SnipNumber snip);  // those written on it

    [[nodiscard]] bool heard(const link::Message& message, HWND from);
    // Whether an editor of ours can have put it there. It is moved away, so nothing else may be named.
    [[nodiscard]] bool isFromEditor(const std::wstring& file, bool isSnip) const;
    // Whether it can be saved there: nowhere, or a whole path to a file of the same kind. A snip can be any picture.
    [[nodiscard]] static bool isPlaceFor(const std::wstring& target, const std::wstring& file, bool isSnip);
    void saveFromEditor(const link::Message& message, HWND from, std::function<void()> keepEdited);
    void showUnchanged(SnipNumber snip, Known& known);  // of a GIF, everywhere that it shows
    void copyFromEditor(const link::Message& message, HWND from);  // or to pin it
    [[nodiscard]] static bool isNextForPin(Known& known);
    void ask(Known& known, HWND from);
    void answer(Known& known, link::Message message);
    void addTrouble(EditorTrouble trouble);
    [[nodiscard]] static bool isKnownAs(const Known& known, std::uint64_t recording, bool isSnip) noexcept;
    // The newest, if it was handed over more than once.
    [[nodiscard]] std::optional<SnipNumber> find(std::uint64_t recording, bool isSnip) const;
    void setOpen(std::uint64_t recording, bool isSnip, bool isOpen);
    [[nodiscard]] SnipNumber numberFor(const link::Message& message);
    [[nodiscard]] std::wstring stemFor(Known& known, const files::Moment& now);
    void draw(SnipNumber snip);
    void takeNew(const NewSnips::Asks& asks);
    void landNew(SnipNumber snip);
    void open(const SavedFile& file, bool isGif, const NewSnips::Asks& asks);
    void openKept(SnipNumber snip);
    void noWindowFor(SnipNumber snip);
    [[nodiscard]] bool canEdit(SnipNumber snip) const;  // a GIF that is whole and can be read
    void edit(SnipNumber snip);
    void pin(SnipNumber snip);
    // Mostly there already. Of an older one there is only the file. Null if that can't be read.
    [[nodiscard]] std::shared_ptr<const Image> pictureOf(SnipNumber snip) const;

    // The snip or GIF that the card is about. Nothing without a card, or if that says something else,
    // such as that a recording was canceled.
    [[nodiscard]] std::optional<SnipNumber> onCard() const;
    // From now on the card and the shortcuts are about this one.
    void begin(SnipNumber snip);
    void save(const std::vector<SaveJob>& jobs);
    // Whether a folder that snips wait for is back, as when a drive was plugged in again.
    void lookForFolders();
    void update();
    void refreshCard();
    void playOnCard();
    void rest(Pins::Rest reason, bool on);
    void show(Notice notice);
    void dropNotice();
    void releaseUnneeded();
    void dropPictures();
    [[nodiscard]] SnipNumber addGif(std::uint64_t recording, std::shared_ptr<const Image> still, const Rect& where);
    void changeSettings(const std::function<void(Settings&)>& how);
    [[nodiscard]] PinFrame pinFrame() const noexcept;
    void showLook();
    void refreshTray();
    void keepFolders();
    void endFirstSnip();
    void changeHints(const std::function<void(Hints&)>& how);  // and what was seen is remembered
    void cleanUpDaily(std::uint64_t now);
    void dropUnneeded();
    [[nodiscard]] bool needsOwnCopy(SnipNumber snip, const Known& known) const;
    void forgetOwnCopies(SnipNumber snip, Known& known);
    // For the end: hears what became of everything that is still being written, and deletes what the
    // person has deleted, needed or not, since nobody could do it later.
    void settle(std::chrono::milliseconds longest);
    void dropOldVersions(Known& known);
    void dropWhatWasHidden();
    void readSettingsAgain();
    void readLookAgain();
    // `snip` is the one that it is for, if there is one. What we have of it stays as long as the window is open.
    [[nodiscard]] std::optional<Folder> pickFolder(SnipNumber snip = 0);

    Places places_;
    Doors doors_;
    bool isClosed_ = false;
    bool isPicking_ = false;
    SnipNumber picksFor_ = 0;
    bool isSnipping_ = false;  // an area is being chosen
    Inbox inbox_;  // before everything that reports to it

    SettingsStore store_;
    Settings settings_;
    FolderSettings folders_;
    Hints hints_{store_.loadHints()};
    WindowsLookWatch look_;
    EventWatch settingsChange_{store_.watch().changed(), [this] { inbox_.add([this] { readSettingsAgain(); }); }};
    EventWatch lookChange_{look_.changed(), [this] { inbox_.add([this] { readLookAgain(); }); }};

    Saving saving_;
    FileNames names_;
    std::map<SnipNumber, Known> known_;
    SnipNumber next_ = 1;
    SnipNumber shown_ = 0;   // the one that the card is about, or was before it was closed
    SnipNumber newest_ = 0;  // the last that was taken, changed or brought back, for the shortcut that pins it
    std::optional<SnipNumber> notCopied_;  // Windows let us have no clipboard
    std::optional<SnipNumber> toDraw_;  // as soon as its file is there
    std::set<SnipNumber> toOpen_;       // the same
    NewSnips newSnips_{[this](HWND window, const link::Message& message) {
        link::Link::letComeForward(window);
        (void)link_->send(window, message);
    }};
    std::optional<SnipNumber> toEdit_;  // the same, as soon as what an editor has saved is here
    std::optional<SnipNumber> toBringBack_;       // the same
    std::optional<Gives> toGive_;  // the same
    // The first snip of somebody new, whose card says more, and since when.
    struct FirstSnip {
        SnipNumber snip;
        Time since;
    };
    std::optional<FirstSnip> firstSnip_;
    // What the card says for once, instead of where the snip is.
    struct Said {
        SnipNumber snip;
        Text words;
    };
    std::optional<Said> said_;
    std::optional<Rect> areaBefore_;
    std::uint64_t cleanedUp_ = 0;                 // when, as Windows keeps the time of files
    std::deque<EditorTrouble> troubles_;  // the first one has the card
    std::optional<Notice> notice_;        // has it next
    std::shared_ptr<const Image> inPreview_;
    // When the card says that a GIF is still being finished
    Alarm takesLong_{[this] {
        saving_.gifTakesLong();
        refreshCard();
    }};
    // Copies that other programs got have to go also while no snips are taken.
    Alarm givenEnds_{[this] {
        files_->dropOldGiven();
        givenEnds_.set(std::chrono::hours(1));
    }};
    Alarm looksAgain_{[this] { releaseUnneeded(); }};  // whether recordings that only a recent GIF needs may stay

    Alarm looksForFolders_{[this] { lookForFolders(); }};  // only set as long as snips wait for one
    bool isLookingForFolders_ = false;

    SmallPictures smallPictures_;
    Worker reading_;  // what is written on a snip, and files for other programs
    Worker looking_;  // for folders, since a network can take a minute to say that there is none
    ui::PreviewWindow preview_;
    std::unique_ptr<ShownGif> cardGif_;  // plays in the preview, as long as the card is about it
    std::wstring cardGifFile_;
    Pins pins_;
    std::unique_ptr<TrayIcon> tray_;
    std::unique_ptr<clipboard::Board> clipboard_;
    std::deque<CopyFor> copying_;  // for what is on its way there, in order
    std::unique_ptr<files::SnipFiles> files_;  // the last to report, so the first to go
    std::unique_ptr<link::Link> link_;
};

}  // namespace snip::app
