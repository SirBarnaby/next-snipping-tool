#include "ui/Paint.h"

#include "theme/AccentLine.h"

#include <algorithm>

namespace snip::ui {

namespace {

bool isHighContrast(const look::Palette& palette) { return palette.edge.alpha != 0; }

// Inside of the place.
void paintLine(const Canvas& canvas, const Rect& place, int width, look::Color color) {
    const Rect inside{place.left + width, place.top + width, place.right - width, place.bottom - width};
    for (const Rect& side : look::outlineAround(inside, width).line) {
        canvas.fill(side, color);
    }
}
// Only in high contrast, and as wide as the lines of letters at this size.
void paintEdge(const Canvas& canvas, const Rect& place, int fontSize, const Colors& colors) {
    if (isHighContrast(colors.palette)) {
        paintLine(canvas, place, std::max(1, fontSize / look::font::Body), colors.palette.edge);
    }
}
// High contrast has only the colors that someone has chosen, and none in between. There the button under
// the pointer gets a line around it, and looks like a chosen one while it is held down.
void paintPointed(const Canvas& canvas, const Rect& place, std::size_t button, int lineWidth, const Colors& colors,
                  const Pointed& pointed) {
    const look::Palette& palette = colors.palette;
    if (pointed.button != button) {
        return;
    }
    if (!isHighContrast(palette)) {
        canvas.fill(place, pointed.pressed ? palette.pressed : palette.hover);
    } else if (pointed.pressed) {
        canvas.fill(place, palette.chosen);
    } else {
        paintLine(canvas, place, lineWidth, palette.chosen);
    }
}
look::Color inkOn(bool isChosen, bool isHeldDown, const look::Palette& palette) {
    return palette.chosenText && (isChosen || (isHeldDown && isHighContrast(palette))) ? *palette.chosenText : palette.text;
}

Rect wholeOf(const Size& size) { return {0, 0, size.width, size.height}; }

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
        paintEdge(canvas, button.place, layout.fontSize, colors);
        paintPointed(canvas, button.place, i, 2 * layout.line, colors, pointed);
        canvas.words(button.place, button.words, layout.fontSize, inkOn(false, pointed.button == i && pointed.pressed, palette), Align::Center);
    }
    // Or it would run into a wallpaper of the same color.
    paintLine(canvas, wholeOf(layout.size), layout.line, palette.panelEdge);
    paintEdge(canvas, wholeOf(layout.size), layout.fontSize, colors);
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
        const int lineWidth = std::max(1, layout.iconSize / 8);
        paintPointed(canvas, button.place, i, lineWidth, colors, pointed);
        // On the accent color, whichever of black and white can be read better.
        const look::Color ink = filled && !palette.chosenText ? look::edgeBeside(colors.accent)
                                                              : inkOn(button.isChosen, pointed.button == i && pointed.pressed, palette);
        canvas.icon(button.icon, button.glyph, layout.iconSize, ink);
        if (!button.words.empty()) {
            canvas.words(button.wordsPlace, button.words, layout.fontSize, ink, Align::Left, Lines::OneWithDots);
            canvas.icon(button.arrow, look::icon::Down, layout.arrowSize, isHighContrast(palette) ? ink : palette.quietText);
        }
        canvas.fill(button.underline, colors.accent);
        if (pointed.focused == i) {
            paintLine(canvas, button.place, lineWidth, palette.text);
        }
    }
    paintEdge(canvas, wholeOf(layout.size), layout.fontSize, colors);
}

void paint(const Canvas& canvas, const PanelLayout& layout, const Colors& colors) {
    const look::Palette& palette = colors.palette;
    canvas.clear(palette.panelEdge);
    canvas.fill(layout.inside, palette.surface);
    for (const PanelLayout::Cell& cell : layout.cells) {
        canvas.fill(cell.place, cell.color);
    }
    for (std::size_t side = 0; side < layout.middle.line.size(); ++side) {
        canvas.fill(layout.middle.inner[side], look::DoubleOutline::InnerColor);
        canvas.fill(layout.middle.line[side], colors.accent);
        canvas.fill(layout.middle.outer[side], look::DoubleOutline::OuterColor);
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
    paintEdge(canvas, wholeOf(layout.size), layout.fontSize, colors);
}

}  // namespace snip::ui
