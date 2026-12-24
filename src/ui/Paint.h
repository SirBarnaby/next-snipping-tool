#pragma once

#include "theme/AccentLine.h"
#include "theme/Look.h"
#include "ui/Canvas.h"
#include "ui/PanelLayout.h"
#include "ui/PreviewLayout.h"
#include "ui/ToolbarLayout.h"

#include <cstddef>
#include <optional>

namespace snip::ui {

// The colors that depend on Windows' own settings.
struct Colors {
    look::Palette palette;
    look::Color accent;
};

// The button under the pointer, and whether it is held down.
struct Pointed {
    std::optional<std::size_t> button;
    bool pressed = false;
    std::optional<std::size_t> focused;  // the one that the keys are for

    friend bool operator==(const Pointed&, const Pointed&) = default;
};

void paint(const Canvas& canvas, const look::DoubleOutline& outline, look::Color accent);
void paint(const Canvas& canvas, const PreviewLayout& layout, const Colors& colors, ID2D1Bitmap* snip,
           const Pointed& pointed = {});
// `behind` is what it lies on, as large as the toolbar. Without it that is one color.
void paint(const Canvas& canvas, const ToolbarLayout& layout, const Colors& colors, const Pointed& pointed = {},
           ID2D1Bitmap* behind = nullptr);
void paint(const Canvas& canvas, const PanelLayout& layout, const Colors& colors);
void paint(const Canvas& canvas, const NoteLayout& layout, const Colors& colors);

}  // namespace snip::ui
