#pragma once

#include "recorder/Area.h"
#include "recorder/Clip.h"
#include "recorder/Mask.h"
#include "recorder/editor/CropFrame.h"

#include <cstddef>
#include <optional>

// Where things are in the editor's window, and what is where the pointer is. In no unit of their
// own: whatever the window measures in.
namespace snip::recorder::editor {

struct Box {
    double left = 0;
    double top = 0;
    double width = 0;
    double height = 0;
};

// The large picture in the room it has: at its real size, or smaller if there is too little room.
class PicturePlace {
public:
    // `pixel` is the size of a pixel on the screen, such as 0.5 at 200% scaling.
    PicturePlace(const View& view, double roomWidth, double roomHeight, double pixel);

    [[nodiscard]] const Box& box() const noexcept { return box_; }  // begins on a whole pixel
    [[nodiscard]] Extent pixels() const noexcept { return pixels_; }  // on the screen

    [[nodiscard]] Mask::Point toRecorded(double x, double y) const noexcept;
    [[nodiscard]] Box ofRecorded(const Area& area) const noexcept;
    // How large a recorded pixel shows.
    [[nodiscard]] double scale() const noexcept { return box_.width / crop_.width(); }

private:
    Area crop_;
    Extent pixels_;
    Box box_;
};

// What a pointer at that place takes hold of. It may miss an edge by `reach`. Nothing if it is
// outside.
[[nodiscard]] std::optional<CropGrip> gripAt(const Box& frame, double x, double y, double reach) noexcept;

// The frames in the strip, from the left edge of what is in view.
struct StripPlace {
    std::size_t frames = 0;
    double frameWidth = 0;
    double before = 0;  // the room before the first frame
    double scrolled = 0;
    double width = 0;  // of what is in view

    [[nodiscard]] double leftOf(std::size_t frame) const noexcept;
    // The frame that comes first, or last, if the end of the strip is dropped there.
    [[nodiscard]] std::size_t firstFrom(double x) const noexcept;
    [[nodiscard]] std::size_t lastUntil(double x) const noexcept;
    // How far to scroll in a second while something is held there. Zero unless it is close to an
    // end, and faster the closer it is.
    [[nodiscard]] double scrollSpeed(double x) const noexcept;
};

}  // namespace snip::recorder::editor
