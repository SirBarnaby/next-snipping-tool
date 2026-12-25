#include "recorder/BarPaint.h"

#include "theme/AccentLine.h"

#include <cstddef>

namespace snip::recorder {
namespace {

// What shapes need so that anybody can make them out, as WCAG has it.
constexpr double EnoughContrast = 3;

void frame(const ui::Canvas& canvas, const Rect& place, int width, look::Color color) {
    canvas.fill({place.left, place.top, place.right, place.top + width}, color);
    canvas.fill({place.left, place.bottom - width, place.right, place.bottom}, color);
    canvas.fill({place.left, place.top + width, place.left + width, place.bottom - width}, color);
    canvas.fill({place.right - width, place.top + width, place.right, place.bottom - width}, color);
}

}  // namespace

void paint(const ui::Canvas& canvas, const BarLayout& layout, const ui::Colors& colors, const ui::Pointed& pointed) {
    const look::Palette& palette = colors.palette;
    // An accent close to the color of the bar can't be seen. Then the button gets an edge, and the
    // mark does without the accent, because a filled one must not look like a hollow one.
    const bool accentStandsOut = look::contrast(colors.accent, palette.surface) >= EnoughContrast;
    const look::Color ink = look::edgeBeside(colors.accent);
    const look::Color markColor = accentStandsOut ? colors.accent : palette.text;

    canvas.clear(palette.surface);
    if (layout.markIsHollow) {
        canvas.ring(layout.mark, 2 * layout.edge, markColor);
    } else {
        canvas.disc(layout.mark, markColor);
    }
    canvas.words(layout.time, layout.timeWords, layout.fontSize, palette.text, ui::Align::Left,
                 ui::Lines::OneWithDots);
    canvas.words(layout.detail, layout.detailWords, layout.fontSize,
                 layout.detailIsQuiet ? palette.quietText : palette.text, ui::Align::Left, ui::Lines::OneWithDots);
    if (!layout.message.empty()) {
        canvas.words(layout.message, layout.messageWords, layout.fontSize, palette.text);
    }

    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        const BarLayout::ButtonPlace& button = layout.buttons[i];
        const bool isStop = button.button == BarButton::Stop;
        if (isStop) {
            canvas.fill(button.place, colors.accent);
        }
        if (pointed.button == i) {
            canvas.fill(button.place, pointed.pressed ? palette.pressed : palette.hover);
        }
        canvas.icon(button.place, button.glyph, layout.iconSize, isStop ? ink : palette.text);
    }
    frame(canvas, {0, 0, layout.size.width, layout.size.height}, layout.edge, palette.panelEdge);
    if (!accentStandsOut) {
        frame(canvas, layout.buttons[static_cast<std::size_t>(BarButton::Stop)].place, layout.edge, ink);
    }
}

}  // namespace snip::recorder
