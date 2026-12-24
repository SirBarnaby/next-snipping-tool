#pragma once

#include "capture/ScreenPicture.h"
#include "capture/Screens.h"
#include "core/Choosing.h"
#include "core/Image.h"
#include "graphics/Device.h"
#include "view/SnipPicture.h"
#include "win/Worker.h"

#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace snip::view {

// One screen as the snip view needs it, and who brings its pictures. A test makes them up.
struct Sight {
    Rect area;
    unsigned dpi = 96;
    graphics::Device device;
    // Until what it returns is gone.
    std::function<std::shared_ptr<void>(capture::Follower& follower)> follow;
    // For a picture that has the mouse pointer in it, see PictureReader.
    capture::PictureReader::ReadApart readApart = {};
};
[[nodiscard]] std::vector<Sight> sightsOf(const std::vector<capture::Screens::One>& screens);

// All screens as they are at one moment, for one snip. Following them starts with Win+Shift, and
// the moment is when S is pressed. Then the pictures are brought into memory too, so that at the
// end nobody waits for the graphics chip.
class Shot : public std::enable_shared_from_this<Shot> {
    struct Token {};

public:
    // Draws the mouse pointer onto a picture. Its corner is where that is in the picture, and may lie
    // outside.
    using DrawPointer = std::function<void(Image& picture, const capture::Pointer& pointer)>;

    // `news` is told whenever another picture is there, on any thread. It must be quick. Without
    // `drawPointer` the pointer is left out.
    [[nodiscard]] static std::shared_ptr<Shot> begin(const std::vector<Sight>& sights, Worker& reader, std::function<void()> news,
                                                     DrawPointer drawPointer = {});
    Shot(Token, const std::vector<Sight>& sights, Worker& reader, std::function<void()> news, DrawPointer drawPointer);
    Shot(const Shot&) = delete;
    Shot& operator=(const Shot&) = delete;

    // S was pressed.
    void fix();

    // Both by the number of the screen in `sights`, and null until they are there.
    [[nodiscard]] std::shared_ptr<const capture::ScreenPicture> picture(std::size_t screen) const;
    // Always without the pointer, so that every color can be read.
    [[nodiscard]] std::shared_ptr<const Image> pixels(std::size_t screen) const;

    // Whether every screen that shows part of this area is in memory.
    [[nodiscard]] bool has(const Rect& area) const;
    // The snip. `line` is the one that was drawn by hand, for a freeform one.
    [[nodiscard]] Image cut(const Rect& area, std::span<const Point> line = {}) const;

    // Stops following those screens whose picture is there. Not from inside `news`.
    void letGo();

private:
    struct Part {
        Rect area;
        graphics::Device device;
        std::unique_ptr<SnipPicture> picture;
        std::shared_ptr<const Image> pixels;
        capture::PictureReader::ReadApart readApart;
        std::shared_ptr<const capture::ScreenPicture> shown;  // only if that isn't the picture as it came
        std::shared_ptr<void> following;  // goes first, because it calls the picture
    };
    void read(std::size_t screen);
    [[nodiscard]] static Image pixelsOf(const Part& part, const capture::ScreenPicture& picture);
    // What people see while they choose an area: what will be in the snip, with the pointer if it is wanted
    // and without one that Windows has drawn into the picture.
    [[nodiscard]] bool isShownAsItCame(const capture::ScreenPicture& picture) const noexcept { return !drawPointer_ && !picture.hasPointer; }
    [[nodiscard]] std::shared_ptr<const capture::ScreenPicture> toShow(const Part& part, const Image& pixels) const;

    Worker& reader_;
    std::function<void()> news_;
    DrawPointer drawPointer_;
    mutable std::mutex mutex_;  // for the pixels
    std::vector<Part> parts_;
};

}  // namespace snip::view
