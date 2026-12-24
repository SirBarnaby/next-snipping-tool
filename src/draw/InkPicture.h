#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "draw/Drawing.h"
#include "ui/Canvas.h"

#include <windows.h>

#include <unknwn.h>

#include <functional>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Input.Inking.h>

namespace snip::draw {

using winrt::Windows::UI::Input::Inking::InkStroke;
using Strokes = winrt::Windows::Foundation::Collections::IIterable<InkStroke>;
using StrokeOf = std::function<InkStroke(StrokeNumber stroke)>;

// What the sheet says, on the part of the picture that stays. Windows itself draws the strokes, so
// that they look just as they did on the screen. One unit of a stroke is one pixel.
[[nodiscard]] Image drawnOn(const Image& picture, const StrokeOf& strokeOf, const Sheet& sheet);
// The whole picture with only what belongs to its ground, see groundOf().
[[nodiscard]] Image groundPicture(const Image& picture, const StrokeOf& strokeOf, const Sheet& sheet);
// How much room a mark takes on the picture. `right` is the right edge of that.
[[nodiscard]] Rect boundsOf(const Mark& mark, const StrokeOf& strokeOf, int right, ui::Fonts& fonts);

// Written words by themselves, as they are on the picture, and where. `right` is the edge of the
// picture. The colors are multiplied by their alpha.
struct WrittenWords {
    Rect place;
    Image picture;
};
[[nodiscard]] WrittenWords writtenWords(const Words& words, int right);

}  // namespace snip::draw
