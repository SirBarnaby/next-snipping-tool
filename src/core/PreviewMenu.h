#pragma once

#include "core/PinShape.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace snip {

// One line of the menu that a click with the right button opens on the preview.
struct PreviewItem {
    enum class Do { OpenFolder, Copy, CopyText, Delete, Settings };
    Do what{};
    std::wstring words;
    bool isChosen = false;
    bool startsGroup = false;

    friend bool operator==(const PreviewItem&, const PreviewItem&) = default;
};

// The same on a pin.
struct PinItem {
    enum class Do {
        Pause,
        Play,
        Copy,
        Draw,
        Edit,
        ActualSize,
        Border,  // `number` is how wide. The line that opens the choice has none
        Shadow,
        Close,
        CloseAll,
    };
    Do what{};
    std::wstring words;
    int number = 0;
    bool isChosen = false;
    bool startsGroup = false;
    bool isInside = false;  // in a menu that the last line without this opens

    friend bool operator==(const PinItem&, const PinItem&) = default;
};
struct PinFacts {
    std::optional<bool> isPlaying;  // nothing for a snip
    bool canEdit = false;           // a GIF, as long as its frames are there
    bool isActualSize = true;
    bool canHaveBorder = true;      // one that can be seen through has none
    PinFrame frame;                 // of all pins
    std::size_t pins = 1;  // all there are
};
[[nodiscard]] std::vector<PinItem> pinMenu(const PinFacts& facts);
// What a border of this width is called, one of pinBorders().
[[nodiscard]] std::wstring borderName(int width);

// `hasSnip` is false for a card that is about something else. Only what was saved has a folder to
// open and a file to delete.
// `canRead` if Windows can read what is written on it, which it can't on a GIF.
[[nodiscard]] std::vector<PreviewItem> previewMenu(bool hasSnip, bool isSaved, bool canRead);

}  // namespace snip
