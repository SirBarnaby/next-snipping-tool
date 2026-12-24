#pragma once

#include "core/Turn.h"
#include "graphics/Device.h"
#include "win/Com.h"

#include <d2d1_1.h>
#include <d3d11_4.h>

namespace snip::graphics {

// Turns pictures on the graphics chip. Every pixel only gets another place.
class Turner {
public:
    explicit Turner(const Device& device);

    // `into` comes from makeTarget() and has the size that `from` has after it was turned.
    void turn(ID3D11Texture2D* from, Turn turn, ID3D11Texture2D* into) const;

private:
    [[nodiscard]] ComPtr<ID2D1Bitmap1> bitmapOf(ID3D11Texture2D* texture, D2D1_BITMAP_OPTIONS options) const;

    ComPtr<ID2D1DeviceContext> drawing_;
    ComPtr<ID3D11Multithread> chip_;
};

}  // namespace snip::graphics
