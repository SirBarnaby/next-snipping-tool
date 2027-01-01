#pragma once

#include "core/PinShape.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace snip {

// The menu of a snip or a GIF: a click with the right button on its card or on its pin, and "..." on the card. Both have
// the same commands in the same order, and what can't be done is left out. The windows for drawing keep to that order too.
struct SnipItem {
    enum class Do {
        Pause,
        Play,
        Copy,
        CopyText,
        Pin,
        Draw,
        Edit,
        Save,  // into the folder that it names
        SaveAs,
        Move,  // `number` is that of SnipFacts::folders, or how many there are for another one
        OpenFolder,
        Share,
        Print,
        OpenWith,
        Delete,
        ActualSize,
        Border,  // `number` is how wide
        Shadow,
        Settings,
        Close,
        CloseAll,
    };
    Do what{};
    std::wstring words;  // with its keys after a tab, as in Windows' own menus
    int number = 0;
    bool isChosen = false;
    bool startsGroup = false;
    bool isInside = false;  // in a menu that the last line without this opens
    // With Ctrl, while a pin has the keys. 0 if it has none that could be looked up like that.
    std::uint8_t key = 0;
    bool isWithShift = false;

    friend bool operator==(const SnipItem&, const SnipItem&) = default;
};

struct SnipFacts {
    struct Pin {
        bool isActualSize = true;
        bool canHaveBorder = true;  // one that can be seen through has none
        PinFrame frame;             // of all pins
        std::size_t pins = 1;       // all there are
    };
    std::optional<Pin> pin;  // or it is the card
    bool isThere = true;     // false for a card that is about something else, or a pin of what has come to nothing
    bool isGif = false;
    bool isFinishing = false;       // a GIF that has no file yet, so little can be done with it
    std::optional<bool> isPlaying;  // one that can be stopped
    bool canRead = false;           // whether Windows can read what is written on it
    bool canEdit = false;           // a GIF, as long as its frames are there
    bool isSaved = false;
    // The folder that Save puts it in. Nothing if it has a file, or will have one.
    std::optional<std::wstring> savesTo;
    bool isFolderChosen = false;        // for all snips. Otherwise Ctrl+S asks for a place, as in the window for drawing
    std::vector<std::wstring> folders;  // that it can be moved to
    // The shortcuts that do this with the newest one, if this is it and they are on
    std::wstring pinKeys;
    std::wstring saveKeys;
};
[[nodiscard]] std::vector<SnipItem> snipMenu(const SnipFacts& facts);
// What Ctrl and this key do on a pin with this menu. Nothing if that can't be done.
[[nodiscard]] std::optional<SnipItem> itemFor(const std::vector<SnipItem>& menu, std::uint8_t key, bool isShift);

// What a border of this width is called, one of pinBorders().
[[nodiscard]] std::wstring borderName(int width);

}  // namespace snip
