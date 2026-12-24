#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "draw/Drawing.h"
#include "ui/Canvas.h"
#include "win/Com.h"

#include <windows.h>

#include <unknwn.h>

#include <d2d1_1.h>
#include <inkrenderer.h>

#include <functional>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Input.Inking.h>

namespace snip::draw {

using winrt::Windows::UI::Input::Inking::InkStroke;
using Strokes = winrt::Windows::Foundation::Collections::IIterable<InkStroke>;
using StrokeOf = std::function<InkStroke(StrokeNumber stroke)>;

// Written words by themselves, as they are on the picture, and where. The colors are multiplied by
// their alpha.
struct WrittenWords {
    Rect place;
    Image picture;
};

// Draws what is on the sheet of one picture. A window keeps one, because getting ready takes longer
// than drawing. Only for one thread, on which COM must be initialized.
class SheetPainter {
public:
    // The picture has to stay for as long as this.
    explicit SheetPainter(const Image& picture) : picture_(picture) {}

    // What the sheet says, on the part of the picture that stays. Windows itself draws the strokes, so
    // that they look just as they did on the screen. One unit of a stroke is one pixel.
    [[nodiscard]] Image drawn(const StrokeOf& strokeOf, const Sheet& sheet);
    // The same for the screen, with the colors multiplied by their alpha.
    [[nodiscard]] Image shown(const StrokeOf& strokeOf, const Sheet& sheet);
    [[nodiscard]] WrittenWords written(const Words& words);
    // How much room a mark takes on the picture.
    [[nodiscard]] Rect boundsOf(const Mark& mark, const StrokeOf& strokeOf);

private:
    using Draw = std::function<void(ID2D1DeviceContext& context)>;

    void getReady();
    [[nodiscard]] Image paint(const Rect& part, const Draw& draw);
    void write(const Words& words);
    [[nodiscard]] Rect placeOf(const Words& words);

    const Image& picture_;
    ui::Fonts fonts_;
    ComPtr<ID2D1DeviceContext> context_;
    ComPtr<ID2D1Bitmap1> page_;  // the picture
    ComPtr<IInkD2DRenderer> ink_;
};

}  // namespace snip::draw
