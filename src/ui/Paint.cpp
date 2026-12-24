#include "ui/Paint.h"

#include "theme/AccentLine.h"

#include <algorithm>

namespace snip::ui {

namespace {

void paintPointed(const Canvas& canvas, const Rect& place, std::size_t button, const Colors& colors,
                  const Pointed& pointed) {
    if (pointed.button == button) {
        canvas.fill(place, pointed.pressed ? colors.palette.pressed : colors.palette.hover);
    }
}

}  // namespace

void paint(const Canvas& canvas, const PreviewLayout& layout, const Colors& colors, ID2D1Bitmap* snip,
           const Pointed& pointed) {
    const look::Palette& palette = colors.palette;
    canvas.clear(palette.surface);
    canvas.fill(layout.mark, colors.accent);
    for (const PreviewLayout::Words& line : layout.lines) {
        canvas.words(line.place, line.words, layout.fontSize, line.quiet ? palette.quietText : palette.text);
    }
    canvas.icon(layout.close, look::icon::Close, layout.closeIconSize, palette.quietText);
    canvas.picture(layout.picture, snip);
    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        const auto& button = layout.buttons[i];
        canvas.fill(button.place, palette.button);
        paintPointed(canvas, button.place, i, colors, pointed);
        canvas.words(button.place, button.words, layout.fontSize, palette.text, Align::Center);
    }
}

void paint(const Canvas& canvas, const ToolbarLayout& layout, const Colors& colors, const Pointed& pointed, ID2D1Bitmap* behind) {
    const look::Palette& palette = colors.palette;
    canvas.clear(palette.surface);
    canvas.picture({0, 0, layout.size.width, layout.size.height}, behind);
    for (const Rect& separator : layout.separators) {
        canvas.fill(separator, palette.separator);
    }
    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        const auto& button = layout.buttons[i];
        const bool filled = button.isChosen && layout.fillsChosen;
        if (button.isChosen) {
            canvas.fill(button.place, filled ? colors.accent : palette.chosen);
        }
        paintPointed(canvas, button.place, i, colors, pointed);
        // On the accent color, whichever of black and white can be read better.
        const look::Color ink = filled ? look::edgeBeside(colors.accent) : palette.text;
        canvas.icon(button.icon, button.glyph, layout.iconSize, ink);
        if (!button.words.empty()) {
            canvas.words(button.wordsPlace, button.words, layout.fontSize, ink, Align::Left, Lines::OneWithDots);
            canvas.icon(button.arrow, look::icon::Down, layout.arrowSize, palette.quietText);
        }
        canvas.fill(button.underline, colors.accent);
        if (pointed.focused == i) {
            const Rect& place = button.place;
            const int width = std::max(1, layout.iconSize / 8);
            for (const Rect& side : {Rect{place.left, place.top, place.right, place.top + width},
                                     Rect{place.left, place.bottom - width, place.right, place.bottom},
                                     Rect{place.left, place.top, place.left + width, place.bottom},
                                     Rect{place.right - width, place.top, place.right, place.bottom}}) {
                canvas.fill(side, palette.text);
            }
        }
    }
}

void paint(const Canvas& canvas, const PanelLayout& layout, const Colors& colors) {
    const look::Palette& palette = colors.palette;
    canvas.clear(palette.panelEdge);
    canvas.fill(layout.inside, palette.surface);
    for (const PanelLayout::Cell& cell : layout.cells) {
        canvas.fill(cell.place, cell.color);
    }
    for (const Rect& side : layout.middle) {
        canvas.fill(side, colors.accent);
    }
    for (const PanelLayout::Row& row : layout.rows) {
        canvas.words(row.label, row.labelWords, layout.fontSize, palette.quietText);
        canvas.fill(row.swatch, row.swatchColor);
        canvas.words(row.value, row.valueWords, layout.fontSize, palette.text, Align::Left, Lines::OneWithDots);
    }
}

void paint(const Canvas& canvas, const NoteLayout& layout, const Colors& colors) {
    canvas.clear(colors.palette.surface);
    canvas.words(layout.place, layout.words, layout.fontSize, colors.palette.text, Align::Left, Lines::Break);
}

}  // namespace snip::ui
