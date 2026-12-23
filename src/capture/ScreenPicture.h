#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "win/Clock.h"
#include "win/Handle.h"

#include <dxgi1_2.h>

namespace snip::capture {

// A whole screen at one moment, on the graphics chip. It never changes, so it can be kept as
// long as it is useful. Its alpha means nothing.
struct ScreenPicture {
    ComPtr<ID3D11Texture2D> texture;
    Rect screen;      // where that screen is on the desktop
    Time appeared{};  // when Windows put this picture together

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
    explicit PictureReader(graphics::Device device);

    // `area` is in pixels of the picture and must lie in it. `reuse` saves getting memory anew
    // if it has the right size. Returns when the graphics chip is done, and holds up nobody else.
    [[nodiscard]] Image read(const ScreenPicture& picture, const Rect& area, Image reuse = {});

private:
    void makeRoom(UINT width, UINT height);

    graphics::Device device_;
    ComPtr<IDXGIDevice2> queue_;
    Handle done_;
    ComPtr<ID3D11Texture2D> readable_;  // may be larger than what is read
    UINT width_ = 0;
    UINT height_ = 0;
};

}  // namespace snip::capture
