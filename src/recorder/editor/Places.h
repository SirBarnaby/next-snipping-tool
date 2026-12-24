#pragma once

#include "recorder/Area.h"
#include "recorder/Clip.h"
#include "recorder/Mask.h"

#include <array>
#include <cstddef>

// Where things are in the editor's window, and what is where the pointer is. In no unit of their
// own: whatever the window measures in.
namespace snip::recorder::editor {

struct Box {
    double left = 0;
    double top = 0;
    double width = 0;
    double height = 0;
};

// A line along the inner side of a box.
struct BoxLine {
    Box box;
    double thickness = 0;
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
    // Around that, from the inside: white, the accent color and black, so that one of them shows on any
    // picture. White and black are one pixel of the screen at every scaling, and all begin on a whole one.
    [[nodiscard]] std::array<BoxLine, 3> linesAround(const Area& area) const noexcept;
    // How large a recorded pixel shows.
    [[nodiscard]] double scale() const noexcept { return box_.width / crop_.width(); }

private:
    Area crop_;
    double pixel_;
    Extent pixels_;
    Box box_;
};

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
