#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

// Every color and size the app draws with. Sizes are for 100% scaling; scaled() makes them right
// for a screen.
//
// Most values were read from Windows' own files on build 19045. The toolbar's are from the look
// the user picked. Windows' own are beside them, because the user has yet to choose between them.
namespace snip::look {

struct Color {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 255;

    friend bool operator==(const Color&, const Color&) = default;
};

constexpr Color rgb(std::uint32_t value, double opacity = 1) noexcept {
    return {static_cast<std::uint8_t>(value >> 16 & 0xFF), static_cast<std::uint8_t>(value >> 8 & 0xFF),
            static_cast<std::uint8_t>(value & 0xFF), static_cast<std::uint8_t>(opacity * 255 + 0.5)};
}

constexpr int scaled(int size, unsigned dpi) noexcept {
    return static_cast<int>((static_cast<unsigned>(size) * dpi + 48) / 96);
}

// The same for words, which also follow Windows' own text size.
constexpr int scaledText(int size, unsigned dpi, int textPercent) noexcept {
    return scaled(size, dpi * static_cast<unsigned>(textPercent) / 100);
}

// Follows Windows' own choices of light and dark. High contrast uses the system's colors instead.
struct Palette {
    Color surface;    // toolbar, panel and preview
    Color windowsToolbar;  // in the look of Windows
    Color menu;       // menus and tooltips
    Color menuEdge;
    Color text;
    Color quietText;  // second lines
    Color separator;
    Color button;
    Color chosen;     // the toolbar button in use, in the look the user picked
    Color panelEdge;
    Color hover;  // neither this nor the next in high contrast, where there is a line instead
    Color pressed;
    std::optional<Color> chosenText;  // on `chosen`, if that isn't `text`
    // Around the toolbar, the preview and its buttons. Only high contrast has one, because everything else
    // may have the same color there.
    Color edge{0, 0, 0, 0};

    friend bool operator==(const Palette&, const Palette&) = default;
};
constexpr bool isHighContrast(const Palette& palette) noexcept { return palette.edge.alpha != 0; }

inline constexpr Palette Light{
    .surface = rgb(0xE6E6E6),
    .windowsToolbar = rgb(0xBABABA),  // Windows' own on 19045 has this over black, white, red, blue and green
    .menu = rgb(0xF2F2F2),
    .menuEdge = rgb(0x000000, 0.14),
    .text = rgb(0x000000),
    .quietText = rgb(0x000000, 0.6),
    .separator = rgb(0x000000, 0.2),
    .button = rgb(0x000000, 0.2),
    .chosen = rgb(0xC4C4C4),
    .panelEdge = rgb(0xB0B0B0),
    .hover = rgb(0x000000, 0.1),
    .pressed = rgb(0x000000, 0.2),
};
inline constexpr Palette Dark{
    .surface = rgb(0x1F1F1F),
    .windowsToolbar = rgb(0x1A1A1A),  // the same over black and white
    .menu = rgb(0x2B2B2B),
    .menuEdge = rgb(0x000000, 0.36),
    .text = rgb(0xFFFFFF),
    .quietText = rgb(0xFFFFFF, 0.6),
    .separator = rgb(0xFFFFFF, 0.2),
    .button = rgb(0xFFFFFF, 0.2),
    .chosen = rgb(0x4A4A4A),
    .panelEdge = rgb(0x484848),
    .hover = rgb(0xFFFFFF, 0.1),
    .pressed = rgb(0xFFFFFF, 0.2),
};

inline constexpr Color Dim = rgb(0x000000, 0.6);  // over what is not chosen
inline constexpr int LineWidth = 1;               // guide lines and edges of an area
// White or black beside a line, at every scaling. Any wider, it would look stronger than the line.
inline constexpr int EdgeWidth = 1;
inline constexpr float HeldButton = 0.97F;  // how large a button is while it is held down, measured on Windows' own
inline constexpr int FlashEdge = 4;  // around the light over a screen that is snipped as a whole, as Windows' own

namespace toolbar {
inline constexpr int Button = 48;  // both as in Windows' own
inline constexpr int Icon = 16;
inline constexpr int ChosenUnderline = 3;
inline constexpr int SeparatorHeight = 20;
inline constexpr int Arrow = 10;
inline constexpr int BesideWords = 10;
inline constexpr int MostWords = 180;  // longer names end in dots
inline constexpr int FromTop = 1;      // of the screen, as Windows' own
}  // namespace toolbar

// The line below it, which says why a key did nothing
namespace note {
inline constexpr int Beside = 12;  // its words
inline constexpr int Above = 7;
inline constexpr int FromToolbar = 8;
}  // namespace note

// What F1 shows on the dimmed screen: names of buttons on lines from them, and a list of keys
namespace help {
inline constexpr Color Line = rgb(0xFFFFFF, 0.7);
inline constexpr Color KeyEdge = rgb(0xFFFFFF, 0.65);
inline constexpr Color Words = rgb(0xFFFFFF);
inline constexpr Color QuietWords = rgb(0xFFFFFF, 0.75);
inline constexpr Color WordsEdge = rgb(0x000000, 0.6);  // around them, for whatever is bright below the dimming
inline constexpr Color Ground = rgb(0x000000, 0.55);    // behind the list
inline constexpr int FromToolbar = 1;  // where the lines begin
inline constexpr int FirstName = 23;   // the middle of the first, from the toolbar
inline constexpr int BetweenNames = 11;
inline constexpr int Arm = 10;  // of a line, toward its name
inline constexpr int BesideArm = 7;
inline constexpr int AboveFolder = 9;  // the name in the middle, which lies below all others
inline constexpr int BelowLine = 4;    // and below the end of its line
inline constexpr int BesideKey = 10;
inline constexpr int Key = 20;    // how high the box around one is, at least
inline constexpr int InKey = 8;   // on both sides of the words in it
inline constexpr int AfterKey = 14;
inline constexpr int BetweenKeys = 11;
inline constexpr int ListBeside = 24;
inline constexpr int ListAbove = 18;
inline constexpr int ListFromBottom = 72;
}  // namespace help

// A hint with a beak
namespace tip {
inline constexpr int Width = 300;
inline constexpr int Padding = 12;
inline constexpr int Beak = 9;
inline constexpr int BeakSide = 10;
inline constexpr int BelowTitle = 2;
inline constexpr int BesideWords = 20;  // in its button
inline constexpr int Close = 38;
inline constexpr int Drag = 4;  // from there on it is no click any more, as in Windows
}  // namespace tip

namespace panel {
inline constexpr int Cell = 12;  // one pixel in the magnifier
inline constexpr int Padding = 8;
inline constexpr int Gap = 10;
inline constexpr int BetweenRows = 2;
inline constexpr int FromPointer = 20;
inline constexpr int MinimalBeside = 10;  // the two lines without a box, from the pointer
inline constexpr int MinimalBelow = 8;
inline constexpr int FromScreenEdge = 16;
}  // namespace panel

inline constexpr int DraggedPicture = 96;  // that hangs on the pointer, as File Explorer's own

// The list of recent snips, in a menu of Windows' own
namespace menu {
inline constexpr int PictureWidth = 64;
inline constexpr int PictureHeight = 40;
inline constexpr Color PictureEdge = rgb(0x000000, 0.2);
}  // namespace menu

namespace preview {
inline constexpr int Play = 40;  // the button in the middle of a GIF that stands still
inline constexpr int PlayIcon = 16;
inline constexpr Color BehindPlay = rgb(0x000000, 0.6);
inline constexpr int Width = 364;  // as Windows' own notifications
inline constexpr int FromScreenEdge = 16;
inline constexpr int Padding = 12;
inline constexpr int Gap = 4;  // between buttons
inline constexpr int BetweenLines = 1;
inline constexpr int Mark = 12;  // the square in the accent color, while saving is on
inline constexpr int AppIcon = 32;  // on a card that is about no snip, as on Windows' own notifications
inline constexpr int Close = 40;
inline constexpr int CloseIcon = 10;
inline constexpr int PictureHeightLikeWindows = 180;
inline constexpr int MostPicture = 260;  // how high the picture can be, from edge to edge
inline constexpr int LeastSeen = 60;     // of it between the two strips
inline constexpr Color Strip = rgb(0x000000, 0.66);  // over the picture, in light and in dark
inline constexpr Color OnStrip = rgb(0xFFFFFF);
inline constexpr Color QuietOnStrip = rgb(0xFFFFFF, 0.8);
inline constexpr Color PointedOnStrip = rgb(0xFFFFFF, 0.2);
inline constexpr Color PressedOnStrip = rgb(0xFFFFFF, 0.3);
inline constexpr int LabelBeside = 10;  // the words in the small label
inline constexpr int LabelAbove = 6;
inline constexpr int StripButton = 40;
inline constexpr int StripPadding = 4;
inline constexpr int LeastIconButton = 48;
inline constexpr int Button = 32;
inline constexpr int BesideWords = 12;  // in a button, at least
inline constexpr int ButtonIcon = 16;   // in one without words
}  // namespace preview

namespace pin {
inline constexpr Color GrayBorder = rgb(0x6E6E6E);  // as around windows that aren't in use
// The shadow of a window of Windows 10, a wide one and a narrow one
inline constexpr int WideBlur = 10;  // it can be seen for about three times as far
inline constexpr int WideDown = 9;
inline constexpr double WideStrength = 0.32;
inline constexpr int NarrowBlur = 2;
inline constexpr int NarrowDown = 2;
inline constexpr double NarrowStrength = 0.15;
// The line below the first one, which says what the mouse does with it
inline constexpr int HintBeside = 12;
inline constexpr int HintAbove = 8;
inline constexpr int HintFromPin = 10;
}  // namespace pin

// The settings window. Windows' own controls bring everything else.
namespace settings {
inline constexpr int CrosshairWidth = 240;  // the example of the two lines
inline constexpr int CrosshairHeight = 90;
inline constexpr int List = 280;  // the pages
inline constexpr int Most = 720;  // a page gets no wider
inline constexpr int Side = 24;
inline constexpr int Top = 19;
inline constexpr int Gap = 16;
inline constexpr int AboveHeading = 12;
inline constexpr int BetweenFolders = 12;
inline constexpr int AboveHelp = 4;
inline constexpr int LeastBelow = 240;  // what scrolls below an example that stays in place
inline constexpr int FolderName = 380;
inline constexpr int Choice = 160;  // wide enough for the words above it, or two lists would differ
inline constexpr int Keys = 200;  // the button with a shortcut on it
}  // namespace settings

namespace font {
inline constexpr wchar_t Words[] = L"Segoe UI";
inline constexpr wchar_t Icons[] = L"Segoe MDL2 Assets";
inline constexpr int Title = 28;
inline constexpr int Heading = 20;
inline constexpr int Body = 14;
inline constexpr int Small = 12;
}  // namespace font

// How thick the line is that high contrast has around our windows. It grows with the words.
constexpr int contrastEdge(int fontSize) noexcept { return std::max(1, fontSize / font::Body); }

// In Windows' own icon font.
namespace icon {
inline constexpr wchar_t Rectangle = 0xF407;
inline constexpr wchar_t Freeform = 0xF408;
inline constexpr wchar_t Window = 0xF7ED;
inline constexpr wchar_t FullScreen = 0xE9A6;
inline constexpr wchar_t Gif = 0xF4A9;
inline constexpr wchar_t Folder = 0xF12B;
inline constexpr wchar_t Save = 0xE74E;
inline constexpr wchar_t Copy = 0xE8C8;
inline constexpr wchar_t Draw = 0xE70F;
inline constexpr wchar_t Move = 0xE8DE;
inline constexpr wchar_t More = 0xE712;
inline constexpr wchar_t Clipboard = 0xE77F;
inline constexpr wchar_t Panel = 0xF272;
inline constexpr wchar_t Delay = 0xE916;
inline constexpr wchar_t Leave = 0xEDAE;  // the toolbar's own cross, a little larger
inline constexpr wchar_t Close = 0xE711;
inline constexpr wchar_t Down = 0xE70D;
inline constexpr wchar_t Settings = 0xE713;
inline constexpr wchar_t Preview = 0xE8A7;
inline constexpr wchar_t Pin = 0xE718;
inline constexpr wchar_t Play = 0xE768;
inline constexpr wchar_t Keyboard = 0xE765;
inline constexpr wchar_t About = 0xE946;
}  // namespace icon

}  // namespace snip::look
