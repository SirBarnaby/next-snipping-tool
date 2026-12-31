#include "ui/Paint.h"

#include "theme/AccentLine.h"

#include <algorithm>

namespace snip::ui {

namespace {

// Only in high contrast, and as wide as the lines of letters at this size.
void paintEdge(const Canvas& canvas, const Rect& place, int fontSize, const Colors& colors) {
    if (isHighContrast(colors.palette)) {
        canvas.frame(place, look::contrastEdge(fontSize), colors.palette.edge);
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
        canvas.frame(place, lineWidth, palette.chosen);
    }
}
look::Color inkOn(bool isChosen, bool isHeldDown, const look::Palette& palette) {
    return palette.chosenText && (isChosen || (isHeldDown && isHighContrast(palette))) ? *palette.chosenText : palette.text;
}

Rect wholeOf(const Size& size) { return {0, 0, size.width, size.height}; }

}  // namespace

void paint(const Canvas& canvas, const look::DoubleOutline& outline, look::Color accent) {
    for (std::size_t side = 0; side < outline.line.size(); ++side) {
        canvas.fill(outline.inner[side], look::DoubleOutline::InnerColor);
        canvas.fill(outline.line[side], accent);
        canvas.fill(outline.outer[side], look::DoubleOutline::OuterColor);
    }
}

void paintAppIcon(const Canvas& canvas, const Rect& place) {
    constexpr look::Color Tile = look::rgb(0x0078D7);
    constexpr look::Color White = look::rgb(0xFFFFFF);
    const int size = place.width();
    const auto fill = [&](const Rect& part) { canvas.fill(part.moved(place.left, place.top), White); };
    canvas.fill(place, Tile);
    const int line = std::max(1, (size + 8) / 16);
    const int edge = size * 3 / 16;
    const int end = size * 11 / 16;
    const int arm = std::max(2, (end - edge) * 3 / 8);
    // The corners of the frame, without the one that is being drawn
    fill({edge, edge, edge + arm, edge + line});
    fill({edge, edge, edge + line, edge + arm});
    fill({end - arm, edge, end, edge + line});
    fill({end - line, edge, end, edge + arm});
    fill({edge, end - line, edge + arm, end});
    fill({edge, end - arm, edge + line, end});
    // The cross pointer there
    const int middle = end - line;
    const int reach = std::max(2, size * 3 / 16);
    fill({middle - reach, middle, middle + line + reach, middle + line});
    fill({middle, middle - reach, middle + line, middle + line + reach});
}

namespace {

// A button that lies on the picture, so it is black and white too. Returns the color for what stands on it.
look::Color paintPointedOnPicture(const Canvas& canvas, const Rect& place, std::size_t button, int lineWidth, const Colors& colors,
                                  const Pointed& pointed) {
    const bool isHeld = pointed.button == button && pointed.pressed;
    if (isHighContrast(colors.palette)) {
        paintPointed(canvas, place, button, lineWidth, colors, pointed);
        return inkOn(false, isHeld, colors.palette);
    }
    if (pointed.button == button) {
        canvas.fill(place, isHeld ? look::preview::PressedOnStrip : look::preview::PointedOnStrip);
    }
    return look::preview::OnStrip;
}

void paintPlay(const Canvas& canvas, const PreviewLayout& layout, const Colors& colors, const Pointed& pointed) {
    if (layout.play.empty()) {
        return;
    }
    const std::size_t number = layout.numberOfPlay();
    const Canvas::Held held(canvas, layout.play, pointed.button == number && pointed.pressed);
    canvas.fill(layout.play, isHighContrast(colors.palette) ? colors.palette.surface : look::preview::BehindPlay);
    const look::Color ink = paintPointedOnPicture(canvas, layout.play, number, 2 * layout.line, colors, pointed);
    canvas.icon(layout.play, look::icon::Play, layout.playIconSize, ink);
}

// Everything lies on the picture, so it is black and white whatever Windows looks like. In high contrast it has the
// colors of that, and nothing shows through.
void paintOnPicture(const Canvas& canvas, const PreviewLayout& layout, const Colors& colors, ID2D1Bitmap* snip, const Pointed& pointed) {
    const look::Palette& palette = colors.palette;
    const bool isContrast = isHighContrast(palette);
    const look::Color ink = isContrast ? palette.text : look::preview::OnStrip;
    canvas.clear(palette.surface);
    canvas.picture(layout.picture, snip);
    for (const Rect& strip : {layout.label, layout.above, layout.below}) {
        canvas.fill(strip, isContrast ? palette.surface : look::preview::Strip);
        if (isContrast && !strip.empty()) {
            canvas.frame(strip, layout.line, palette.panelEdge);
        }
    }
    canvas.fill(layout.mark, colors.accent);
    for (const PreviewLayout::Words& line : layout.lines) {
        canvas.words(line.place, line.words, layout.fontSize, line.quiet && !isContrast ? look::preview::QuietOnStrip : ink);
    }
    if (!layout.close.empty()) {
        const std::size_t number = layout.numberOfClose();
        const Canvas::Held held(canvas, layout.close, pointed.button == number && pointed.pressed);
        const look::Color color = paintPointedOnPicture(canvas, layout.close, number, 2 * layout.line, colors, pointed);
        canvas.icon(layout.close, look::icon::Close, layout.closeIconSize, color);
    }
    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        const auto& button = layout.buttons[i];
        const Canvas::Held held(canvas, button.place, pointed.button == i && pointed.pressed);
        paintEdge(canvas, button.place, layout.fontSize, colors);
        const look::Color color = paintPointedOnPicture(canvas, button.place, i, 2 * layout.line, colors, pointed);
        if (button.glyph != 0) {
            canvas.icon(button.icon, button.glyph, layout.buttonIconSize, color);
        } else {
            canvas.words(button.place, button.words, layout.fontSize, color, Align::Center);
        }
    }
    paintPlay(canvas, layout, colors, pointed);
    // Or it would run into a wallpaper of the same color.
    canvas.frame(wholeOf(layout.size), layout.line, palette.panelEdge);
    paintEdge(canvas, wholeOf(layout.size), layout.fontSize, colors);
}

}  // namespace

void paint(const Canvas& canvas, const PreviewLayout& layout, const Colors& colors, ID2D1Bitmap* snip,
           const Pointed& pointed) {
    if (layout.isOnPicture) {
        paintOnPicture(canvas, layout, colors, snip, pointed);
        return;
    }
    const look::Palette& palette = colors.palette;
    canvas.clear(palette.surface);
    canvas.fill(layout.mark, colors.accent);
    if (!layout.appIcon.empty()) {
        paintAppIcon(canvas, layout.appIcon);
    }
    for (const PreviewLayout::Words& line : layout.lines) {
        canvas.words(line.place, line.words, layout.fontSize, line.quiet ? palette.quietText : palette.text);
    }
    // This one only gets brighter, as on Windows' own notification.
    canvas.icon(layout.close, look::icon::Close, layout.closeIconSize,
                pointed.button == layout.numberOfClose() ? palette.text : palette.quietText);
    canvas.picture(layout.picture, snip);
    paintPlay(canvas, layout, colors, pointed);
    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        const auto& button = layout.buttons[i];
        const Canvas::Held held(canvas, button.place, pointed.button == i && pointed.pressed);
        canvas.fill(button.place, palette.button);
        paintEdge(canvas, button.place, layout.fontSize, colors);
        paintPointed(canvas, button.place, i, 2 * layout.line, colors, pointed);
        const look::Color ink = inkOn(false, pointed.button == i && pointed.pressed, palette);
        if (button.glyph != 0) {
            canvas.icon(button.icon, button.glyph, layout.buttonIconSize, ink);
        } else {
            canvas.words(button.place, button.words, layout.fontSize, ink, Align::Center);
        }
    }
    // Or it would run into a wallpaper of the same color.
    canvas.frame(wholeOf(layout.size), layout.line, palette.panelEdge);
    paintEdge(canvas, wholeOf(layout.size), layout.fontSize, colors);
}

void paint(const Canvas& canvas, const ToolbarLayout& layout, const Colors& colors, const Pointed& pointed) {
    const look::Palette& palette = colors.palette;
    canvas.clear(layout.isLikeWindows ? palette.windowsToolbar : palette.surface);
    for (const Rect& separator : layout.separators) {
        canvas.fill(separator, palette.separator);
    }
    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        const auto& button = layout.buttons[i];
        const Canvas::Held held(canvas, button.place, pointed.button == i && pointed.pressed);
        const bool filled = button.isChosen && layout.isLikeWindows;
        if (button.isChosen) {
            canvas.fill(button.place, filled ? colors.accent : palette.chosen);
        }
        const int lineWidth = std::max(1, layout.iconSize / 8);
        paintPointed(canvas, button.place, i, lineWidth, colors, pointed);
        // On the accent color, whichever of black and white can be read better.
        look::Color ink = filled && !palette.chosenText ? look::edgeBeside(colors.accent)
                                                        : inkOn(button.isChosen, pointed.button == i && pointed.pressed, palette);
        if (filled && isHighContrast(palette)) {
            canvas.fill(button.icon, palette.surface);  // as Windows does it there
            ink = palette.text;
        }
        canvas.icon(button.icon, button.glyph, layout.iconSize, ink);
        if (!button.words.empty()) {
            canvas.words(button.wordsPlace, button.words, layout.fontSize, ink, Align::Left, Lines::OneWithDots);
        }
        if (!button.arrow.empty()) {
            canvas.icon(button.arrow, look::icon::Down, layout.arrowSize, isHighContrast(palette) ? ink : palette.quietText);
        }
        canvas.fill(button.underline, colors.accent);
        if (pointed.focused == i) {
            canvas.frame(button.place, lineWidth, palette.text);
        }
    }
    paintEdge(canvas, wholeOf(layout.size), layout.fontSize, colors);
}

// Words that can be read on anything, with an edge of the opposite color around them.
void paintOnAnything(const Canvas& canvas, const Rect& place, const std::wstring& words, int fontSize, look::Color ink, look::Color edge) {
    for (int y = -look::EdgeWidth; y <= look::EdgeWidth; ++y) {
        for (int x = -look::EdgeWidth; x <= look::EdgeWidth; ++x) {
            if (x != 0 || y != 0) {
                canvas.words(place.moved(x, y), words, fontSize, edge);
            }
        }
    }
    canvas.words(place, words, fontSize, ink);
}

void paint(const Canvas& canvas, const PanelLayout& layout, const Colors& colors) {
    const look::Palette& palette = colors.palette;
    if (layout.isMinimal) {
        canvas.clear({0, 0, 0, 0});
        const bool isContrast = isHighContrast(palette);  // then only with the colors that are chosen in Windows
        const look::Color ink = isContrast ? palette.text : look::rgb(layout.isOnBright ? 0x000000 : 0xFFFFFF);
        const look::Color edge = isContrast ? palette.surface : look::rgb(layout.isOnBright ? 0xFFFFFF : 0x000000);
        const look::Color letters = isContrast ? ink : look::readable(colors.accent, colors.shades, edge);
        for (const PanelLayout::Row& row : layout.rows) {
            paintOnAnything(canvas, row.label, row.labelWords, layout.fontSize, letters, edge);
            paintOnAnything(canvas, row.value, row.valueWords, layout.fontSize, ink, edge);
        }
        return;
    }
    canvas.clear(palette.panelEdge);
    canvas.fill(layout.inside, palette.surface);
    for (const PanelLayout::Cell& cell : layout.cells) {
        canvas.fill(cell.place, cell.color);
    }
    paint(canvas, layout.middle, colors.accent);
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

void paint(const Canvas& canvas, const HelpLayout& layout, const Colors& colors) {
    namespace help = look::help;
    // White on what is dimmed, whatever Windows looks like. In high contrast it has the colors of that, on their own
    // ground, or some of them couldn't be read there.
    const look::Palette& palette = colors.palette;
    const bool isContrast = isHighContrast(palette);
    canvas.clear({0, 0, 0, 0});
    canvas.fill(layout.ground, isContrast ? palette.surface : help::Ground);
    if (isContrast) {
        canvas.frame(layout.ground, look::contrastEdge(layout.fontSize), palette.edge);
        std::ranges::for_each(layout.lines, [&](const Rect& line) { canvas.fill(line.grown(look::EdgeWidth), palette.surface); });
        std::ranges::for_each(layout.words, [&](const HelpLayout::Words& each) { canvas.fill(each.place.grown(look::EdgeWidth), palette.surface); });
    }
    std::ranges::for_each(layout.lines, [&](const Rect& line) { canvas.fill(line, isContrast ? palette.text : help::Line); });
    for (const HelpLayout::Words& each : layout.words) {
        if (isContrast) {
            canvas.words(each.place, each.words, layout.fontSize, palette.text);
        } else {
            paintOnAnything(canvas, each.place, each.words, layout.fontSize, each.isQuiet ? help::QuietWords : help::Words, help::WordsEdge);
        }
    }
    for (const HelpLayout::Key& each : layout.keys) {
        canvas.fill(each.place, isContrast ? palette.surface : help::Ground);
        canvas.frame(each.place, layout.line, isContrast ? palette.text : help::KeyEdge);
        canvas.words(each.place, each.words, layout.keySize, isContrast ? palette.text : help::Words, Align::Center);
    }
}

void paint(const Canvas& canvas, const PinHintLayout& layout, const Colors& colors) {
    const look::Palette& palette = colors.palette;
    const bool isContrast = isHighContrast(palette);
    canvas.clear(palette.menu);
    canvas.frame(wholeOf({layout.place.width(), layout.place.height()}), isContrast ? look::contrastEdge(layout.fontSize) : layout.line,
                 isContrast ? palette.edge : look::pin::GrayBorder);
    canvas.words(layout.words, layout.said, layout.fontSize, palette.text);
}

void paint(const Canvas& canvas, const TipLayout& layout, const Colors& colors, const Pointed& pointed) {
    using Part = TipLayout::Part;
    const look::Palette& palette = colors.palette;
    const bool isContrast = isHighContrast(palette);
    const int line = isContrast ? look::contrastEdge(layout.fontSize) : layout.line;
    const look::Color edge = isContrast ? palette.edge : palette.panelEdge;
    const auto isPointed = [&](Part part) { return pointed.button == static_cast<std::size_t>(part); };
    canvas.clear({0, 0, 0, 0});
    canvas.fill(layout.box, palette.menu);
    canvas.frame(layout.box, line, edge);
    const Rect beak{layout.beak.x - layout.beakSide, layout.beak.y, layout.beak.x + layout.beakSide, layout.box.top};
    canvas.beak(beak, edge);
    canvas.beak(beak.moved(0, line), palette.menu);  // over the line below it, so that both are one
    canvas.strong(layout.title, layout.titleWords, layout.fontSize, palette.text);
    canvas.words(layout.words, layout.saidWords, layout.fontSize, palette.text);
    // This one only gets brighter, as on the preview.
    canvas.icon(layout.close, look::icon::Close, layout.closeIconSize, isPointed(Part::Close) ? palette.text : palette.quietText);
    const bool isHeld = isPointed(Part::Button) && pointed.pressed;
    const Canvas::Held held(canvas, layout.button, isHeld);
    canvas.fill(layout.button, palette.button);
    paintEdge(canvas, layout.button, layout.fontSize, colors);
    paintPointed(canvas, layout.button, static_cast<std::size_t>(Part::Button), 2 * layout.line, colors, pointed);
    canvas.words(layout.button, layout.buttonWords, layout.fontSize, inkOn(false, isHeld, palette), Align::Center);
}

}  // namespace snip::ui
