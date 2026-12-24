#pragma once

#include "core/Rect.h"
#include "recorder/Hundredths.h"
#include "ui/Measure.h"

#include <array>
#include <cstdint>
#include <string>

namespace snip::recorder {

enum class BarButton { PauseOrResume, Stop, Cancel };

// What the bar beside a recording says.
struct BarFacts {
    Hundredths length{0};
    std::uint64_t bytes = 0;  // of the GIF so far
    bool paused = false;
    bool cannotRecordWindow = false;  // one that is in the area comes out black
};

struct BarSettings {
    unsigned dpi = 96;
    int textPercent = 100;  // Windows' own text size, 100 to 225
    wchar_t decimalPoint = L'.';
    bool growsUp = false;  // a second row goes above the first, so that the buttons stay put
};

// Where everything in the bar goes, in pixels from its upper left corner. Nothing in the first row
// moves while the numbers grow, or when the recording is paused. Only at 100 minutes the bar gets
// wider once, on the side away from the buttons.
struct BarLayout {
    struct ButtonPlace {
        BarButton button{};
        Rect place;
        wchar_t glyph = 0;
    };

    ui::Size size;
    int edge = 0;  // the width of the line around the bar
    int fontSize = 0;
    int iconSize = 0;
    Rect mark;
    bool markIsHollow = false;
    Rect time;
    std::wstring timeWords;
    Rect detail;  // the size of the GIF, or that it is paused
    std::wstring detailWords;
    std::wstring detailName;  // its tooltip, and what Narrator calls it
    bool detailIsQuiet = true;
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

// Where the bar stands beside the recorded area.
enum class BarSide { Below, Above, Inside };

// Below the area if there is room for the bar at its tallest, else above, else inside. So it never
// changes sides during a recording. All areas are on the desktop; `workArea` is the area's own
// screen without the taskbar.
[[nodiscard]] BarSide sideOfBar(const Rect& area, int tallest, const Rect& workArea, unsigned dpi) noexcept;

// The bar with its right side in line with that of the area, moved as far as it takes to lie whole
// in the work area.
[[nodiscard]] Rect placeBar(BarSide side, const Rect& area, ui::Size bar, const Rect& workArea, unsigned dpi) noexcept;

// Once somebody has dragged the bar, the upper right corner of its row with the buttons is what stays,
// whatever the bar has to say. This is where that corner is, and where the bar goes for it.
[[nodiscard]] Point rowCorner(const BarLayout& layout, const Rect& bar) noexcept;
[[nodiscard]] Rect placeBarAt(Point corner, const BarLayout& layout, const Rect& workArea) noexcept;

}  // namespace snip::recorder
