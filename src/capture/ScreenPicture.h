#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "win/Clock.h"
#include "win/Handle.h"

#include <dxgi1_2.h>

#include <cstddef>
#include <functional>
#include <span>

namespace snip::capture {

// A whole screen at one moment, on the graphics chip. It never changes, so it can be kept as
// long as it is useful. Its alpha means nothing.
struct ScreenPicture {
    ComPtr<ID3D11Texture2D> texture;
    Rect screen;      // where that screen is on the desktop
    Time appeared{};  // when Windows put this picture together
    // Windows has drawn the mouse pointer into the texture, see DrawnPointer. Whatever else is in there is
    // right, and PictureReader has a way around it.
    bool hasPointer = false;

    // The picture has pixels of its own, from 0, 0. Areas on the desktop that spans all screens
    // must be moved before they mean anything in it.
    [[nodiscard]] Rect whole() const noexcept { return {0, 0, screen.width(), screen.height()}; }
    // The part of the picture that shows this area of the desktop.
    [[nodiscard]] Rect part(const Rect& desktopArea) const noexcept {
        const Rect here = desktopArea.intersected(screen);
        return here.empty() ? Rect{} : here.moved(-screen.left, -screen.top);
    }
};

// Brings parts of pictures into memory. Each thread needs its own.
class PictureReader {
public:
    // What reads a place on the desktop without the pointer. Without one it is readWithGdi().
    using ReadApart = std::function<Image(const Rect& place)>;
    explicit PictureReader(graphics::Device device, ReadApart readApart = {});

    // `area` is in pixels of the picture and must lie in it. Returns when the graphics chip is
    // done, and holds up nobody else. If the picture has the pointer in it, the pixels don't come from
    // there but from the screen as it is now. So read it soon. Throws ScreenTaken while the PC is locked or
    // Windows asks for an administrator.
    [[nodiscard]] Image read(const ScreenPicture& picture, const Rect& area);
    // Several areas at once, and nothing between them. `take` gets the rows of each, which are good
    // only until it returns.
    using Take = std::function<void(const Rect& area, const std::byte* rows, std::size_t stride)>;
    void read(const ScreenPicture& picture, std::span<const Rect> areas, const Take& take);

private:
    void makeRoom(UINT width, UINT height);
    // Tells the graphics chip to copy them to where they can be read, and returns at once. `all` is the
    // smallest area with all of them in it.
    void askFor(const ScreenPicture& picture, std::span<const Rect> areas, const Rect& all);
    void waitAndTake(std::span<const Rect> areas, const Rect& all, const Take& take);

    graphics::Device device_;
    ReadApart readApart_;
    ComPtr<IDXGIDevice2> queue_;
    Handle done_;
    ComPtr<ID3D11Texture2D> readable_;  // may be larger than what is read
    UINT width_ = 0;
    UINT height_ = 0;
};

}  // namespace snip::capture
