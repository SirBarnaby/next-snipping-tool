#pragma once

#include <cstdint>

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

// Follows Windows' own choices of light and dark. High contrast uses the system's colors instead.
struct Palette {
    Color surface;    // toolbar, panel and preview, where nothing shines through
    Color menu;       // menus and tooltips
    Color menuEdge;
    Color text;
    Color quietText;  // second lines
    Color separator;
    Color button;
    Color chosen;     // the toolbar button in use, in the look the user picked
    Color panelEdge;
    Color hover;
    Color pressed;

    friend bool operator==(const Palette&, const Palette&) = default;
};

inline constexpr Palette Light{
    .surface = rgb(0xE6E6E6),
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

namespace toolbar {
inline constexpr int Button = 56;
inline constexpr int Icon = 20;
inline constexpr int ChosenUnderline = 3;
inline constexpr int WindowsButton = 48;
inline constexpr int WindowsIcon = 16;
inline constexpr int SeparatorHeight = 20;
inline constexpr int Arrow = 10;
inline constexpr int BesideWords = 10;
inline constexpr int MostWords = 180;  // longer names end in dots
inline constexpr int FromTop = 8;      // of the screen. Still to be compared with Windows' own
}  // namespace toolbar

namespace panel {
inline constexpr int Cell = 12;  // one pixel in the magnifier
inline constexpr int Padding = 8;
inline constexpr int Gap = 10;
inline constexpr int BetweenRows = 2;
inline constexpr int Swatch = 10;
inline constexpr int FromPointer = 20;
inline constexpr int FromScreenEdge = 16;
}  // namespace panel

namespace preview {
inline constexpr int Width = 276;
inline constexpr int WidthLikeWindows = 364;
inline constexpr int FromScreenEdge = 16;
inline constexpr int Padding = 12;
inline constexpr int Gap = 4;  // between buttons
inline constexpr int Mark = 12;  // the square in the accent color, while saving is on
inline constexpr int Close = 40;
inline constexpr int CloseIcon = 10;
inline constexpr int PictureHeight = 155;  // a whole 16:9 screen from edge to edge
inline constexpr int PictureHeightLikeWindows = 180;
inline constexpr int Button = 32;
inline constexpr int BesideWords = 12;  // in a button, at least
}  // namespace preview

namespace font {
inline constexpr wchar_t Words[] = L"Segoe UI";
inline constexpr wchar_t Icons[] = L"Segoe MDL2 Assets";
inline constexpr int Body = 14;
inline constexpr int Small = 12;
}  // namespace font

}  // namespace snip::look
