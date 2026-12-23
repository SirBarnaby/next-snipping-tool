#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "win/Clock.h"

#include <memory>

namespace snip::capture {

// A whole screen at one moment, on the graphics chip. It never changes, so it can be kept as
// long as it is useful. Its alpha means nothing.
struct ScreenPicture {
    ComPtr<ID3D11Texture2D> texture;
    Rect screen;      // where that screen is on the desktop
    Time appeared{};  // when Windows put this picture together
};

// Brings parts of pictures into memory. Each thread needs its own.
class PictureReader {
public:
    explicit PictureReader(graphics::Device device) : device_(std::move(device)) {}

    // `area` is in pixels of the screen and must lie on it. `reuse` saves getting memory anew
    // if it has the right size. Returns when the graphics chip is done, and holds up nobody else.
    [[nodiscard]] Image read(const ScreenPicture& picture, const Rect& area, Image reuse = {});

private:
    graphics::Device device_;
    ComPtr<ID3D11Texture2D> readable_;
};

}  // namespace snip::capture
