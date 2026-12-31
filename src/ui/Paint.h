#pragma once

#include "theme/AccentLine.h"
#include "theme/Look.h"
#include "ui/Canvas.h"
#include "ui/HelpLayout.h"
#include "ui/PanelLayout.h"
#include "ui/PreviewLayout.h"
#include "ui/TipLayout.h"
#include "ui/ToolbarLayout.h"

#include <cstddef>
#include <optional>

namespace snip::ui {

// The colors that depend on Windows' own settings.
struct Colors {
    look::Palette palette;
    look::Color accent;
    look::AccentShades shades = {};
};

// The button under the pointer, by its number, and whether it is held down.
struct Pointed {
    std::optional<std::size_t> button;
    bool pressed = false;
    std::optional<std::size_t> focused;  // the one that the keys are for

    friend bool operator==(const Pointed&, const Pointed&) = default;
};

void paint(const Canvas& canvas, const look::DoubleOutline& outline, look::Color accent);
// The app's icon in a square: a blue tile, as Windows 10's own apps have, with the frame and the pointer of a snip.
// All in whole pixels, so that it stays sharp when it is small.
void paintAppIcon(const Canvas& canvas, const Rect& place);
void paint(const Canvas& canvas, const PreviewLayout& layout, const Colors& colors, ID2D1Bitmap* snip,
           const Pointed& pointed = {});
void paint(const Canvas& canvas, const ToolbarLayout& layout, const Colors& colors, const Pointed& pointed = {});
void paint(const Canvas& canvas, const PanelLayout& layout, const Colors& colors);
void paint(const Canvas& canvas, const NoteLayout& layout, const Colors& colors);
void paint(const Canvas& canvas, const HelpLayout& layout, const Colors& colors);
void paint(const Canvas& canvas, const PinHintLayout& layout, const Colors& colors);
// Its buttons are pointed at by TipLayout::Part.
void paint(const Canvas& canvas, const TipLayout& layout, const Colors& colors, const Pointed& pointed = {});

}  // namespace snip::ui
