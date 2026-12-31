#pragma once

#include "core/Rect.h"
#include "text/Text.h"
#include "ui/Measure.h"
#include "ui/ToolbarLayout.h"

#include <string>
#include <vector>

namespace snip::ui {

// A key that has no button, and what it does.
struct KeyMeaning {
    std::wstring key;
    Text meaning{};
};

struct HelpFacts {
    const ToolbarLayout& toolbar;
    Rect toolbarPlace;  // both of these on the desktop
    Rect screen;
    std::wstring gifKeys;  // the shortcut for it, or nothing
    std::vector<KeyMeaning> keys;
    unsigned dpi = 96;
    int textPercent = 100;
};

// What F1 shows while an area is chosen: below the toolbar the name of each button, on a line from it, and far
// below that what the other keys do.
struct HelpLayout {
    struct Words {
        Rect place;
        std::wstring words;
        bool isQuiet = false;

        friend bool operator==(const Words&, const Words&) = default;
    };
    struct Key {
        Rect place;  // the box around it
        std::wstring words;

        friend bool operator==(const Key&, const Key&) = default;
    };

    Rect place;  // on the desktop. Everything else is in pixels from its upper left corner
    int fontSize = 0;
    int keySize = 0;
    int line = 0;  // how wide the one around a key is
    std::vector<Rect> lines;
    std::vector<Words> words;
    std::vector<Key> keys;
    Rect ground;  // behind the list of keys

    friend bool operator==(const HelpLayout&, const HelpLayout&) = default;
};

// The lines get longer toward the middle, so none of them runs through a name.
[[nodiscard]] HelpLayout layOutHelp(const HelpFacts& facts, const MeasureWords& measure);

// The same list for Narrator.
[[nodiscard]] std::wstring spoken(const std::vector<KeyMeaning>& keys);

}  // namespace snip::ui
