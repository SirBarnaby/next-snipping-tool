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

}  // namespace snip::graphics
