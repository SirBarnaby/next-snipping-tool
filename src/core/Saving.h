#pragma once

#include "text/Text.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace snip {

struct Folder {
    std::wstring path;
    std::wstring name;  // as shown

    friend bool operator==(const Folder& a, const Folder& b) { return a.path == b.path; }
};

using SnipNumber = std::uint64_t;  // rises with each snip

// Write this snip into that folder.
struct SaveJob {
    SnipNumber snip = 0;
    Folder folder;

    friend bool operator==(const SaveJob&, const SaveJob&) = default;
};

enum class SaveFailure { FolderGone, DiskFull, NoPermission, DriveGone, NetworkGone };

// A line with its values not yet put in.
struct Line {
    Text name{};
    std::vector<std::wstring> values;

    [[nodiscard]] std::wstring words() const;
};

// What the preview says and offers.
struct Card {
    enum class Button { SaveTo, StopSaving, SaveTheseToo, ChooseFolder, Undo, OpenFolder, Pin, Draw, Move };
    struct Offer {
        Button button{};
        Line label;
    };

    std::vector<Line> lines;  // none while the first file is still being written
    std::vector<Offer> offers;
    bool staysOpen = false;  // until the person closes it
};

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
    // Nothing if there is nothing to show.
    [[nodiscard]] std::optional<Card> card(bool likeWindows) const;

private:
    enum class Showing { Nothing, Copied, Series, Stopped, AfterStopping, Saved, Failed };
    enum class State { Kept, Writing, Waiting, Saved };
    struct Snip {
        SnipNumber number;
        State state;
        Folder folder;  // unless only kept
        SaveFailure why{};
    };

    [[nodiscard]] Snip* find(SnipNumber number) noexcept;
    [[nodiscard]] SaveJob save(Snip& snip, const Folder& folder);
    void startCount(Showing showing, const Folder& folder);
    void forgetFinished();

    std::optional<Folder> chosen_;
    Folder lastUsed_;
    Folder stopped_;  // what was chosen before saving was stopped
    std::vector<Snip> snips_;  // the newest last
    std::vector<SnipNumber> sinceStopping_;

    Showing showing_ = Showing::Nothing;
    Folder cardFolder_;  // the one the card counts for
    std::size_t cardCount_ = 0;
};

}  // namespace snip
