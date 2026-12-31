#pragma once

#include "editing/Places.h"

#include <cstddef>

// Where things are in the editor's window, see editing/Places.h too.
namespace snip::recorder::editor {

using editing::Box;
using editing::PicturePlace;
using editing::Zoom;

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
