#pragma once

#include "controls/Xaml.h"
#include "core/CropFrame.h"
#include "editing/Places.h"

#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <array>
#include <functional>
#include <optional>

namespace snip::draw {

// The frame for cropping in Easy mode, as Windows' own app has it: what goes is dark, and there is a round grip on
// each corner. A key moves the one that has the focus.
class CropCorners {
public:
    struct Doors {
        std::function<editing::Area()> frame;  // as it is now
        std::function<void(const editing::Area& from, CropGrip grip, int right, int down)> drag;
    };

    // Fills this layer, which lies over the picture and has its units. Hidden at first.
    CropCorners(const controls::xaml::Controls::Canvas& layer, Doors doors);

    // `unit` is how large one of the screen's is there, so that corners and lines stay the same at every zoom.
    void show(const editing::Area& picture, double unit);
    void hide();

private:
    struct Corner {
        CropGrip grip{};
        controls::xaml::Controls::ContentControl part;
    };
    void bind(const Corner& corner);
    [[nodiscard]] editing::Spot spotOf(const controls::xaml::Input::PointerRoutedEventArgs& pointer) const;

    controls::xaml::Controls::Canvas layer_;
    Doors doors_;
    controls::xaml::Shapes::Path outside_;
    controls::xaml::Shapes::Rectangle edge_;
    std::array<Corner, 4> corners_;

    struct Drag {
        editing::Area from;
        editing::Spot start;
    };
    std::optional<Drag> drag_;
};

}  // namespace snip::draw
