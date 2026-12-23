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

using SnipNumber = std::uint64_t;  // rises with each snip, from 1

// Write this snip into that folder.
struct SaveJob {
    SnipNumber snip = 0;
    Folder folder;

    friend bool operator==(const SaveJob&, const SaveJob&) = default;
};

enum class SaveFailure { FolderGone, DiskFull, NoPermission, DriveGone, NetworkGone, FileInUse };

// Why something couldn't be saved there, as a sentence of its own.
[[nodiscard]] std::wstring reasonWords(SaveFailure why, const Folder& folder);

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

    // The buttons.
    void undoStop();
    [[nodiscard]] std::vector<SaveJob> saveTheseToo();
    [[nodiscard]] std::optional<SaveJob> saveLast();  // Save, and its shortcut. Saving stays as it is
    void movedLast(const Folder& folder);
    // From the card that says saving failed. Only this sends waiting snips somewhere else.
    [[nodiscard]] std::vector<SaveJob> chooseForWaiting(const Folder& folder);

    // What became of a job.
    void saved(SnipNumber snip);
    void failed(SnipNumber snip, SaveFailure why);
    // The folder is there again, or it is time for another try.
    [[nodiscard]] std::vector<SaveJob> tryAgain(const Folder& folder) const;
    [[nodiscard]] std::size_t waiting() const noexcept;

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
    };

    [[nodiscard]] Snip* find(SnipNumber number) noexcept;
    [[nodiscard]] SaveJob save(Snip& snip, const Folder& folder);
    void startCount(const Folder& folder);
    [[nodiscard]] bool isSinceStopping(const Snip& snip) const noexcept;
    [[nodiscard]] Card failureCard() const;

    std::optional<Folder> chosen_;
    Folder lastUsed_;
    std::vector<Snip> snips_;  // the newest last

    Showing showing_ = Showing::Nothing;
    bool failureOpen_ = false;
    Folder countFolder_;
    std::size_t count_ = 0;
    Folder stopped_;  // what was chosen before saving was stopped
    SnipNumber lastBeforeStopping_ = 0;
};

}  // namespace snip
