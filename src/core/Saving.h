#pragma once

#include "core/Card.h"

#include <cstddef>
#include <cstdint>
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
    [[nodiscard]] std::optional<SaveJob> snipTaken(SnipNumber snip);
    // Whether the newest snip got onto the clipboard. Without word of it, it did.
    void copied(bool worked) noexcept { isCopied_ = worked; }

    // The buttons.
    void undoStop();
    [[nodiscard]] std::vector<SaveJob> saveTheseToo();
    [[nodiscard]] std::optional<SaveJob> saveLast();  // Save, and its shortcut. Saving stays as it is
    // The same for one that an editor hands over and that has no file yet.
    [[nodiscard]] SaveJob saveOnce(SnipNumber snip);
    // A new version is written over its file in that folder. Nobody has to be told unless that
    // fails, and then it waits like any other.
    void saveAgain(SnipNumber snip, const Folder& folder);
    void moved(SnipNumber snip, const Folder& folder);
    // From the card that says saving failed. Only this sends waiting snips somewhere else.
    [[nodiscard]] std::vector<SaveJob> chooseForWaiting(const Folder& folder);

    // What became of a job.
    void saved(SnipNumber snip);
    void failed(SnipNumber snip, SaveFailure why);
    // A new version couldn't even be kept, so everything is as it was before saveOnce() or saveAgain().
    void takenBack(SnipNumber snip);
    // One that was still waiting when the app ended. It is tried again like any other.
    void goOn(const SaveJob& left);
    // Everything that waits, for another try.
    [[nodiscard]] std::vector<SaveJob> tryAgain() const;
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
    enum class State { Kept, Writing, Waiting, Saved };
    struct Snip {
        SnipNumber number;
        State state;
        Folder folder;  // unless only kept
        SaveFailure why{};
        bool isAgain = false;  // its file is there, and only a newer version is on its way
        State before = State::Kept;  // a newer version came
    };

    [[nodiscard]] Snip* find(SnipNumber number) noexcept;
    // An editor can come back with one that was forgotten long ago. The newest still comes last.
    [[nodiscard]] Snip& findOrAdd(SnipNumber number, State state);
    [[nodiscard]] SaveJob save(Snip& snip, const Folder& folder);
    void startCount(const Folder& folder);
    [[nodiscard]] bool isSinceStopping(const Snip& snip) const noexcept;
    [[nodiscard]] Card failureCard() const;

    std::optional<Folder> chosen_;
    Folder lastUsed_;
    std::vector<Snip> snips_;  // the newest last

    Showing showing_ = Showing::Nothing;
    bool failureOpen_ = false;
    bool isCopied_ = true;
    Folder countFolder_;
    std::size_t count_ = 0;
    Folder stopped_;  // what was chosen before saving was stopped
    SnipNumber lastBeforeStopping_ = 0;
};

}  // namespace snip
