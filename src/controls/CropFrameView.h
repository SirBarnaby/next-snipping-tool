#pragma once

#include "controls/Xaml.h"
#include "core/CropFrame.h"

#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <array>
#include <optional>

namespace snip::controls {

// The frame around what stays, over a picture that is being cropped: the rest is dimmed, and there
// are grips at the sides and corners. What it means is decided elsewhere, see core/CropFrame.h.
class CropFrameView {
public:
    // Fills this layer, which lies over the picture. Hidden at first.
    explicit CropFrameView(xaml::Controls::Canvas layer);

    // Both in the units of the layer. `unit` is how large one of the screen's is there, so that
    // edge and grips stay the same if the layer is zoomed.
    void show(const winrt::Windows::Foundation::Rect& picture, const winrt::Windows::Foundation::Rect& frame,
              double unit = 1);
    void hide();

private:
    xaml::Controls::Canvas layer_;
    xaml::Shapes::Path cutOff_;
    xaml::Shapes::Rectangle edge_;
    std::array<xaml::Shapes::Ellipse, 8> grips_;
};

// The mouse pointer for what lies under it, or the usual one.
void showCropCursor(std::optional<CropGrip> grip);

}  // namespace snip::controls
