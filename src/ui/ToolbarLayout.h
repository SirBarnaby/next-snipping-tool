#pragma once

#include "core/Rect.h"
#include "ui/Measure.h"

#include <optional>
#include <string>
#include <vector>

namespace snip {
struct Settings;
}

namespace snip::ui {

enum class ToolbarButton { Rectangle, Freeform, Window, FullScreen, Gif, Folder, Panel, Delay, Settings, Close };

// The buttons to show, in order. Those of Windows' own tool are always there, the others as set.
// The folder button also shows whenever a folder is chosen, whatever the look.
[[nodiscard]] std::vector<ToolbarButton> toolbarButtons(const Settings& settings, bool folderChosen);

struct ToolbarState {
    ToolbarButton chosen = ToolbarButton::Rectangle;
    bool records = false;  // the button for a GIF is chosen as well
    std::optional<std::wstring> folder;  // its name, or nothing for the clipboard only
};

// Two ways to draw the same toolbar: the look the user picked, and Windows' own.
struct ToolbarStyle {
    bool isLikeWindows;  // it has another color, and the accent color fills the button in use, instead of a line below
    bool hasEdgeOutside = false;  // the line of high contrast lies around the buttons, not over them
};
[[nodiscard]] ToolbarStyle pickedStyle() noexcept;
[[nodiscard]] ToolbarStyle windowsStyle(bool isHighContrast = false) noexcept;

struct ToolbarLayout {
    struct ButtonPlace {
        ToolbarButton button{};
        Rect place;
        Rect icon;
        wchar_t glyph = 0;
        Rect underline;  // empty if it has none
        bool isChosen = false;
        // Only the folder button has words, and only while a folder is chosen
        std::wstring words;
        Rect wordsPlace;
        Rect arrow;

        friend bool operator==(const ButtonPlace&, const ButtonPlace&) = default;
    };

    Size size;
    int fromTop = 0;
    int iconSize = 0;
    int arrowSize = 0;
    int fontSize = 0;
    bool isLikeWindows = false;
    std::vector<ButtonPlace> buttons;
    std::vector<Rect> separators;

    friend bool operator==(const ToolbarLayout&, const ToolbarLayout&) = default;
};

// What a button is called, for its tooltip and for Narrator.
[[nodiscard]] std::wstring nameOf(const ToolbarLayout::ButtonPlace& button);
// The key that does the same without the toolbar, or nothing.
[[nodiscard]] std::wstring keyOf(ToolbarButton button);

[[nodiscard]] ToolbarLayout layOutToolbar(const std::vector<ToolbarButton>& buttons, const ToolbarState& state,
                                          const ToolbarStyle& style, unsigned dpi, int textPercent,
                                          const MeasureWords& measure);

// The line below the toolbar, which says why a key did nothing.
struct NoteLayout {
    Size size;
    int fontSize = 0;
    Rect place;  // of the words
    std::wstring words;

    friend bool operator==(const NoteLayout&, const NoteLayout&) = default;
};
[[nodiscard]] NoteLayout layOutNote(std::wstring words, int widest, unsigned dpi, int textPercent, const MeasureWords& measure);

}  // namespace snip::ui
