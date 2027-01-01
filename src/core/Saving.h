#pragma once

#include "core/Card.h"
#include "text/Text.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace snip {

struct Folder {
    std::wstring path;
    std::wstring name;  // as shown

    friend bool operator==(const Folder& a, const Folder& b) { return a.path == b.path; }
};

// Named as folderName() does.
[[nodiscard]] Folder folderAt(const std::wstring& path);

using SnipNumber = std::uint64_t;  // rises with each snip, from 1

// A file as we wrote it.
struct SavedFile {
    std::wstring place;       // empty if there is none yet
    std::uint64_t stamp = 0;  // when it was written, as Windows tells it. With another stamp it is
                              // another file, which must not be written over

    friend bool operator==(const SavedFile&, const SavedFile&) = default;
};

// Write this snip into that folder.
struct SaveJob {
    SnipNumber snip = 0;
    Folder folder;

    friend bool operator==(const SaveJob&, const SaveJob&) = default;
};

enum class SaveFailure { FolderGone, DiskFull, NoPermission, DriveGone, NetworkGone, FileInUse };
// In a sentence, for the second line of a card.
[[nodiscard]] std::wstring reasonOf(SaveFailure why, const Folder& folder);
// What was changed in an editor couldn't be written. Without a reason the editor itself is gone,
// and the changes with it.
[[nodiscard]] Card changesNotSavedCard(std::optional<SaveFailure> why, bool isSnip = false);

// A recording was canceled. Undo finishes it, as Stop would have.
[[nodiscard]] Card canceledCard();
// Only says something. `why` is there if the person can do something about it.
[[nodiscard]] Card noticeCard(Text what, std::optional<SaveFailure> why);

// The first one that somebody sees, right after setup. `keys` take a snip.
[[nodiscard]] Card welcomeCard(const std::wstring& keys);

// What the person says when a window with changes is closed.
enum class SaveAnswer { Save, DontSave, Cancel };

// Where snips go, and what the preview says about it. There is one choice: a folder, or the
// clipboard only. The clipboard gets every snip in both cases, which is not decided here.
class Saving {
public:
    // Used by Save when no folder was ever used.
    explicit Saving(Folder usual) : lastUsed_(std::move(usual)) {}

    // The choice in the toolbar. Nothing means the clipboard only.
    void choose(std::optional<Folder> folder);
    [[nodiscard]] const std::optional<Folder>& chosen() const noexcept { return chosen_; }

    // The mouse was let go. What is chosen at this moment counts.
    // `note` is a second line for its card, if there is more to say about it.
    [[nodiscard]] std::optional<SaveJob> snipTaken(SnipNumber snip, std::wstring note = {});

    // ---- a GIF. Its recording is over at once, and its file comes a while later
    // What is chosen at this moment counts here too. `note` says why it ended, if nobody asked it to.
    void gifStopped(SnipNumber gif, std::wstring note);
    void gifTakesLong() noexcept { isSlow_ = true; }  // so the card says what it waits for
    enum class Clipboard { Copied, HasNewer };
    // The file is there. If something newer is on the clipboard, or another card has come, the GIF
    // gets a card of its own once that one is closed.
    [[nodiscard]] std::optional<SaveJob> gifFinished(SnipNumber gif, Clipboard clipboard);
    void gifFailed(SnipNumber gif);  // there is none
    // A crash had left it. It is saved if a folder is chosen, and otherwise has a card of its own.
    [[nodiscard]] std::optional<SaveJob> gifFound(SnipNumber gif, std::wstring note);
    [[nodiscard]] bool isFinishing(SnipNumber gif) const noexcept;
    [[nodiscard]] bool isWaiting(SnipNumber snip) const noexcept;  // for its folder
    // Whether saveTo() would still do something.
    [[nodiscard]] bool canSave(SnipNumber snip) const noexcept;
    [[nodiscard]] bool isLast(SnipNumber snip) const noexcept { return !snips_.empty() && snips_.back().number == snip; }
    // Whether it has a card of its own, or will have one.
    [[nodiscard]] bool hasOwnCard(SnipNumber gif) const noexcept;
    // The snip or GIF whose own card is the one that shows.
    [[nodiscard]] std::optional<SnipNumber> ownCard() const noexcept;
    void ownCardCopied();

    // The person has brought an older one back from the list, and it is on the clipboard again. Its
    // card lies over all others, and nothing about it counts as part of a series. `isSaved` if it
    // is in a folder already.
    // `keepsOther` if the card that is there comes again after that.
    void cameBack(SnipNumber snip, bool isSaved, bool keepsOther = false);
    // The one that the card speaks of, so that its picture and its buttons are about that one too.
    // Nothing without a card.
    [[nodiscard]] std::optional<SnipNumber> about() const noexcept;
    [[nodiscard]] bool showsFailure() const noexcept { return failureOpen_ && !back_; }

    // Whether the newest snip got onto the clipboard, or the one that was brought back, while its card
    // is there. Without word of it, it did.
    void copied(bool worked) noexcept;

    // The buttons.
    void undoStop();
    [[nodiscard]] std::vector<SaveJob> saveTheseToo();
    [[nodiscard]] std::optional<SaveJob> saveLast();  // the shortcut for it. Saving stays as it is
    [[nodiscard]] std::optional<SaveJob> saveShown();  // Save on the card, which may be about an older GIF
    // The one of these two that has this number, into a folder that was chosen for it. Saving stays as it is too.
    [[nodiscard]] std::optional<SaveJob> saveTo(SnipNumber snip, const Folder& folder);
    // The same for one that an editor hands over and that has no file yet.
    [[nodiscard]] SaveJob saveOnce(SnipNumber snip);
    // The same into a folder that was chosen for it, also if it has a file elsewhere.
    [[nodiscard]] SaveJob saveOnceTo(SnipNumber snip, const Folder& folder);
    // A new version is written over its file in that folder. Nobody has to be told unless that
    // fails, and then it waits like any other.
    void saveAgain(SnipNumber snip, const Folder& folder);
    void moved(SnipNumber snip, const Folder& folder);
    // It was saved, but has no file any more, and is to be saved once more.
    void hasNoFile(SnipNumber snip) noexcept;
    // The person has deleted it, so it waits for no folder either.
    void deleted(SnipNumber snip) noexcept;
    // From the card that says saving failed. Only this sends waiting snips somewhere else.
    [[nodiscard]] std::vector<SaveJob> chooseForWaiting(const Folder& folder);

    // What became of a job.
    void saved(SnipNumber snip);
    void failed(SnipNumber snip, SaveFailure why);
    // A new version couldn't even be kept, so everything is as it was before saveOnce() or saveAgain().
    void takenBack(SnipNumber snip);
    // One that was still waiting when the app ended. It is tried again like any other.
    void goOn(const SaveJob& left);
    // The folders that snips wait for, each once. Without those that one is on its way to again.
    [[nodiscard]] std::vector<Folder> waitedFor() const;
    // Another try with the first that waits for this folder. If it gets there, so can the others.
    [[nodiscard]] std::optional<SaveJob> tryAgain(const Folder& folder);
    [[nodiscard]] std::vector<SaveJob> tryOthers(SnipNumber saved);
    [[nodiscard]] std::size_t waiting() const noexcept;
    // Opens the card about what waits again, from the notification area.
    void showWaiting() noexcept { failureOpen_ = waiting() > 0; }
    [[nodiscard]] const Folder& lastUsed() const noexcept { return lastUsed_; }

    void cardClosed();
    // Nothing if there is nothing to show. It has every button; keepWantedButtons() takes away
    // those that are switched off.
    [[nodiscard]] std::optional<Card> card() const;

private:
    // The card below a failure card, which covers it until it is closed.
    enum class Showing { Nothing, Copied, Counting, Stopped };
    enum class State {
        Unfinished,  // a GIF without its file. If it has a folder it goes there then
        Kept,
        Writing,
        Waiting,
        Saved,
    };
    struct Snip {
        SnipNumber number;
        State state;
        Folder folder;  // unless only kept
        SaveFailure why{};
        bool isTried = false;  // it waits, and is on its way once more
        bool isAgain = false;  // its file is there, and only a newer version is on its way
        State before = State::Kept;  // a newer version came
        std::wstring note;           // the second line of its card, such as why a recording ended by itself
        bool isOnlyReady = false;    // a GIF that isn't on the clipboard, because something newer is
    };
    // A GIF that came too late for the card it had.
    struct OwnCard {
        SnipNumber gif;
        bool wasFound;
        bool isCopied = false;
    };
    // A snip or GIF that was brought back.
    struct BackCard {
        SnipNumber snip;
        bool isSaved;
        bool isCopied = true;
        std::optional<Folder> goesTo = {};  // once its card has saved or moved it
    };

    [[nodiscard]] Snip* find(SnipNumber number) noexcept;
    // An editor can come back with one that was forgotten long ago. The newest still comes last.
    [[nodiscard]] Snip& findOrAdd(SnipNumber number, State state);
    [[nodiscard]] SaveJob save(Snip& snip, const Folder& folder);
    // These two open the card about this one.
    void open(SnipNumber about, const std::optional<Folder>& folder);
    void startCount(SnipNumber about, const Folder& folder);
    void dropOwnCard(SnipNumber number);
    [[nodiscard]] bool isSinceStopping(const Snip& snip) const noexcept;
    [[nodiscard]] Card failureCard() const;
    [[nodiscard]] Card cardOf(const OwnCard& own) const;
    [[nodiscard]] Card cardOf(const BackCard& back) const;
    // The first line, or none as long as there is nothing to say, and then why a recording ended.
    void write(Card& card, std::wstring words) const;

    std::optional<Folder> chosen_;
    Folder lastUsed_;
    std::vector<Snip> snips_;  // the newest last

    Showing showing_ = Showing::Nothing;
    bool failureOpen_ = false;
    SnipNumber shownBelow_ = 0;  // the one that Copied, Counting or Stopped speak of
    bool isCopied_ = true;
    bool isSlow_ = false;  // the newest GIF
    std::optional<BackCard> back_;  // lies over all others
    std::deque<OwnCard> own_;
    Folder countFolder_;
    std::size_t count_ = 0;
    Folder stopped_;  // what was chosen before saving was stopped
    SnipNumber lastBeforeStopping_ = 0;
};

}  // namespace snip
