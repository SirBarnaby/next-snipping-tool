#include "recorder/BarPaint.h"

#include "theme/AccentLine.h"

#include <algorithm>
#include <cstddef>

namespace snip::recorder {
namespace {

// What shapes need so that anybody can make them out, as WCAG has it.
constexpr double EnoughContrast = 3;

// In high contrast it is as with the buttons of the app: a line around the one under the pointer, which looks like
// a chosen one while it is held down. Stop looks like that by itself, so it is the other way round there.
void paintButton(const ui::Canvas& canvas, const BarLayout& layout, const BarLayout::ButtonPlace& button, const ui::Colors& colors,
                 bool isPointedAt, bool isHeld) {
    const look::Palette& palette = colors.palette;
    const ui::Canvas::Held held(canvas, button.place, isHeld);
    const bool isStop = button.button == BarButton::Stop;
    const bool usesLines = isHighContrast(palette);
    const look::Color onAccent = palette.chosenText.value_or(look::edgeBeside(colors.accent));
    const bool isFilled = usesLines ? isStop != isHeld : isStop;
    if (isFilled) {
        canvas.fill(button.place, usesLines ? palette.chosen : colors.accent);
    }
    if (isPointedAt && !usesLines) {
        canvas.fill(button.place, isHeld ? palette.pressed : palette.hover);
    } else if (isPointedAt && (isStop || !isHeld)) {
        canvas.frame(button.place, 2 * layout.edge, isFilled ? onAccent : palette.chosen);
    }
    if (button.button == BarButton::MoveArea) {
        for (const Rect& part : arrowsOn(button.place, layout.iconSize, layout.edge)) {
            canvas.fill(part, palette.text);
        }
        return;
    }
    canvas.icon(button.place, button.glyph, layout.iconSize, isFilled ? onAccent : palette.text);
}

}  // namespace

void paint(const ui::Canvas& canvas, const BarLayout& layout, const ui::Colors& colors, const ui::Pointed& pointed) {
    const look::Palette& palette = colors.palette;
    // An accent close to the color of the bar can't be seen. Then the button gets an edge, and the
    // mark does without the accent, because a filled one must not look like a hollow one.
    const bool accentStandsOut = look::contrast(colors.accent, palette.surface) >= EnoughContrast;
    const look::Color markColor = accentStandsOut ? colors.accent : palette.text;

    canvas.clear(palette.surface);
    if (layout.markIsHollow) {
        canvas.ring(layout.mark, 2 * layout.edge, markColor);
    } else {
        canvas.disc(layout.mark, markColor);
    }
    canvas.words(layout.time, layout.timeWords, layout.fontSize, palette.text, ui::Align::Left,
                 ui::Lines::OneWithDots);
    for (const BarLayout::Fact& fact : layout.facts) {
        canvas.words(fact.place, fact.words, layout.fontSize, fact.isQuiet ? palette.quietText : palette.text, ui::Align::Left,
                     ui::Lines::OneWithDots);
    }
    canvas.fill(layout.separator, palette.separator);
    if (!layout.message.empty()) {
        canvas.words(layout.message, layout.messageWords, layout.fontSize, palette.text);
    }

    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        paintButton(canvas, layout, layout.buttons[i], colors, pointed.button == i, pointed.button == i && pointed.pressed);
    }
    canvas.frame({0, 0, layout.size.width, layout.size.height}, layout.edge, palette.panelEdge);
    if (const auto stop = std::ranges::find(layout.buttons, BarButton::Stop, &BarLayout::ButtonPlace::button);
        !accentStandsOut && stop != layout.buttons.end()) {
        canvas.frame(stop->place, layout.edge, isHighContrast(palette) ? palette.edge : look::edgeBeside(colors.accent));
    }
}

}  // namespace snip::recorder
