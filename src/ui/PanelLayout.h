#pragma once

#include "core/Rect.h"
#include "theme/Look.h"
#include "ui/Measure.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace snip {
struct Settings;
}

namespace snip::ui {

// What the panel beside the crosshair can say.
struct PanelFacts {
    static constexpr int Side = 9;  // pixels that the magnifier shows in each direction
    std::array<look::Color, Side * Side> pixels{};  // around the pointer, row by row
    Point position;
    std::optional<Size> area;             // nothing until an area is being drawn
    std::optional<std::wstring> folder;  // its name, or nothing for the clipboard only

    [[nodiscard]] look::Color color() const noexcept { return pixels[pixels.size() / 2]; }
};

struct PanelLayout {
    struct Cell {
        Rect place;
        look::Color color;
    };
    struct Row {
        Rect label;
        std::wstring labelWords;
        Rect swatch;  // empty except for the color
        look::Color swatchColor;
        Rect value;
        std::wstring valueWords;
    };

    Size size;  // nothing if every part is switched off
    int fontSize = 0;
    Rect inside;
    std::vector<Cell> cells;
    std::vector<Rect> middle;  // the line around the pixel that points
    std::vector<Row> rows;
};

// The panel keeps its size while the numbers change, so it doesn't jump about.
[[nodiscard]] PanelLayout layOutPanel(const Settings& settings, const PanelFacts& facts, unsigned dpi, int textPercent,
                                      const MeasureWords& measure);

}  // namespace snip::ui
