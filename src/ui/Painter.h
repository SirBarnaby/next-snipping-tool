#pragma once

#include "core/Image.h"
#include "ui/Canvas.h"
#include "ui/Measure.h"
#include "win/Com.h"

#include <wincodec.h>

#include <functional>

namespace snip::ui {

// Draws into memory instead of onto the screen. Whoever draws the same thing again and again keeps
// one, because getting ready takes longer than drawing. COM must be initialized on its thread.
class Painter {
public:
    using Draw = std::function<void(const Canvas& canvas, ID2D1RenderTarget& target)>;

    // Good until the next one is drawn.
    [[nodiscard]] const Image& paint(Size size, Fonts& fonts, const Draw& draw);

private:
    ComPtr<IWICImagingFactory> pictures_;
    ComPtr<ID2D1Factory> factory_;
    ComPtr<IWICBitmap> drawn_;
    ComPtr<ID2D1RenderTarget> target_;
    Image image_;
};

}  // namespace snip::ui
