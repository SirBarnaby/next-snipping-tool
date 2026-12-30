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

// How large the picture shows, and which part of it if not all has room.
struct Zoom {
    static constexpr std::uint32_t Fit = 0;  // at its real size, or smaller if there is too little room
    // Larger ones are whole multiples, so that every pixel is a square.
    static constexpr std::array<std::uint32_t, 10> Steps = {10, 25, 50, 75, 100, 200, 300, 400, 600, 800};

    std::uint32_t percent = Fit;
    Mask::Point middle = {};  // of what is in view, in recorded pixels

    friend bool operator==(const Zoom&, const Zoom&) = default;
};

// The large picture in the room it has.
class PicturePlace {
public:
    // `pixel` is the size of a pixel on the screen, such as 0.5 at 200% scaling.
    PicturePlace(const View& view, double roomWidth, double roomHeight, double pixel, const Zoom& zoom = {});

    [[nodiscard]] const Box& box() const noexcept { return box_; }  // begins on a whole pixel
    [[nodiscard]] Extent pixels() const noexcept { return pixels_; }  // on the screen
    // What it shows at, compared to the GIF.
    [[nodiscard]] std::uint32_t percent() const noexcept;
    [[nodiscard]] bool hasRoom() const noexcept { return box_.width <= room_.width && box_.height <= room_.height; }

    // The size to make the picture in. If it shows larger than it is, only the part that is in view gets
    // enlarged, this many times.
    [[nodiscard]] Extent made() const noexcept { return made_; }
    [[nodiscard]] std::uint32_t times() const noexcept { return pixels_.width > made_.width ? pixels_.width / made_.width : 1; }
    struct Part {
        Area area;  // of the picture as it is made
        Box box;
    };
    // `around` is how far beyond the room the picture can be seen.
    [[nodiscard]] Part inView(double around) const noexcept;

    // The next larger or smaller step.
    [[nodiscard]] std::uint32_t nextPercent(bool isLarger) const noexcept;
    // Another size, and what is there now stays there.
    [[nodiscard]] Zoom zoomedAt(double x, double y, std::uint32_t percent) const noexcept;
    // The picture moves by this.
    [[nodiscard]] Zoom moved(double right, double down) const noexcept;

    [[nodiscard]] Mask::Point toRecorded(double x, double y) const noexcept;
    [[nodiscard]] Box ofRecorded(const Area& area) const noexcept;
    // Around that, from the inside: white, the accent color and black, so that one of them shows on any
    // picture. White and black are one pixel of the screen at every scaling, and all begin on a whole one.
    [[nodiscard]] std::array<BoxLine, 3> linesAround(const Area& area) const noexcept;
    // How large a recorded pixel shows.
    [[nodiscard]] double scale() const noexcept { return box_.width / crop_.width(); }

private:
    [[nodiscard]] Mask::Point middle() const noexcept { return toRecorded(room_.width / 2, room_.height / 2); }

    Area crop_;
    Extent size_;  // of the GIF
    double pixel_;
    Box room_;
    Zoom zoom_;
    Extent pixels_;
    Extent made_;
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
