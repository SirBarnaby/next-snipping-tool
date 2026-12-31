#pragma once

#include "core/Rect.h"
#include "recorder/Hundredths.h"
#include "ui/Measure.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace snip::recorder {

enum class BarButton { PauseOrResume, Stop, Cancel };

// What the bar at a recording says.
struct BarFacts {
    Hundredths length{0};
    std::uint64_t bytes = 0;  // of the GIF so far
    int frames = 0;           // in it
    int framesPerSecond = 0;  // of late
    ui::Size area;            // that is recorded
    bool paused = false;
    bool cannotRecordWindow = false;  // one that is in the area comes out black
};

struct BarSettings {
    unsigned dpi = 96;
    int textPercent = 100;  // Windows' own text size, 100 to 225
    wchar_t decimalPoint = L'.';
    bool growsUp = false;  // a second row goes above the first, so that the buttons stay put
    int width = 0;         // that it should have, see widthOfBar(). 0 if it only needs room for everything
};

// Where everything in the bar goes, in pixels from its upper left corner. Nothing in the first row
// moves while the numbers grow, or when the recording is paused. Only at 100 minutes and at 10,000
// frames the numbers after them move once, and never the buttons.
struct BarLayout {
    struct ButtonPlace {
        BarButton button{};
        Rect place;
        wchar_t glyph = 0;
    };
    // A number, or that it is paused.
    struct Fact {
        Rect place;
        std::wstring words;
        std::wstring name;  // its tooltip, and what Narrator calls it
        bool isQuiet = true;
    };

    ui::Size size;
    int edge = 0;  // the width of the line around the bar
    int fontSize = 0;
    int iconSize = 0;
    Rect mark;
    bool markIsHollow = false;
    Rect time;
    std::wstring timeWords;
    std::vector<Fact> facts;  // from left to right. The last ones are missing if the bar is narrow
    std::array<ButtonPlace, 3> buttons;
    Rect message;  // empty if there is none
    std::wstring messageWords;
};

[[nodiscard]] BarLayout layOutBar(const BarFacts& facts, const BarSettings& settings,
                                  const ui::MeasureWords& measure);

// Minutes and seconds, such as 0:03 and 75:12.
[[nodiscard]] std::wstring timeWords(Hundredths length);
// Such as 13.6 KB.
[[nodiscard]] std::wstring sizeWords(std::uint64_t bytes, wchar_t decimalPoint);

// Where the bar is, seen from the recorded area. Below and above it lies along the line around the
// area and belongs to it, like the title bar of a window.
enum class BarSide { Below, Above, Inside };

// Below the area if there is room for the bar at its tallest, else above, else inside. All areas are
// on the desktop; `workArea` is the area's own screen without the taskbar.
[[nodiscard]] BarSide sideOfBar(const Rect& area, int tallest, const Rect& workArea, unsigned dpi) noexcept;

// How wide the bar should be: as the area with its line, as far as that is in the work area. Inside it
// covers something, so there it takes no more room than it needs, and this is 0.
[[nodiscard]] int widthOfBar(BarSide side, const Rect& area, const Rect& workArea, unsigned dpi) noexcept;

// The bar with its right side in line with that of the area, moved as far as it takes to lie whole
// in the work area.
[[nodiscard]] Rect placeBar(BarSide side, const Rect& area, ui::Size bar, const Rect& workArea, unsigned dpi) noexcept;

// An area of that size on a screen, as near as it gets.
[[nodiscard]] Rect keptOn(const Rect& screen, const Rect& area) noexcept;

// Inside the area the bar can be dragged by itself. From then on the upper right corner of its row with
// the buttons is what stays, whatever the bar has to say. This is where that corner is, and where the bar goes for it.
[[nodiscard]] Point rowCorner(const BarLayout& layout, const Rect& bar) noexcept;
[[nodiscard]] Rect placeBarAt(Point corner, const BarLayout& layout, const Rect& workArea) noexcept;

}  // namespace snip::recorder
