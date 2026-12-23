#pragma once

#include "win/Com.h"

#include <d3d11.h>

namespace snip::graphics {

// The graphics chip that drives a screen. The context may be used from several threads.
struct Device {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
};

[[nodiscard]] Device createDevice(IDXGIAdapter* adapter);

// A texture for pixels of the screen. Readable ones can be brought into memory, the others drawn.
[[nodiscard]] ComPtr<ID3D11Texture2D> makeTexture(const Device& device, UINT width, UINT height, bool readable);

}  // namespace snip::graphics
