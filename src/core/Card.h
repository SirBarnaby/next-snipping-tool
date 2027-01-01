#pragma once

#include <string>
#include <vector>

namespace snip {

struct Settings;

// What the preview says and offers, in finished words.
struct Card {
    enum class Button {
        SaveTo,
        SaveElsewhere,  // a small one with a folder on it, beside the one before
        StopSaving,
        SaveTheseToo,
        ChooseFolder,
        Undo,
        OpenFolder,
        EditAgain,
        UndoCancel,  // of a recording
        Copy,
        Pin,
        Draw,
        Move,
        More,  // everything else, in a menu
        TakeSnip,
        Settings,
    };
    struct Offer {
        Button button{};
        std::wstring words;
        bool aboutSaving = false;  // these come first, in rows of their own

        friend bool operator==(const Offer&, const Offer&) = default;
    };

    std::vector<std::wstring> lines;  // none while the first file is still being written
    std::vector<Offer> offers;
    bool hasMark = false;    // the square in the accent color, which means that snips are saved
    bool staysOpen = false;  // until the person closes it
    bool showsButtons = false;  // from the start, also while nothing points at it
    bool isFromApp = false;  // about no snip, with the app's own icon
    std::wstring atRest;  // stands there instead of the lines while the buttons are out of sight

    friend bool operator==(const Card&, const Card&) = default;
};

// Takes away the buttons that are switched off. Those that keep a snip from getting lost, or
// that end saving, always stay.
void keepWantedButtons(Card& card, const Settings& settings);

// Whether the buttons are what the card is there for, such as Undo. Then they have to be in sight.
[[nodiscard]] bool isForItsButtons(const Card& card) noexcept;

}  // namespace snip
