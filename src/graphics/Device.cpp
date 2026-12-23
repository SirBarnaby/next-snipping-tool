#include "graphics/Device.h"

#include <d3d11_4.h>

namespace snip::graphics {

Device createDevice(IDXGIAdapter* adapter) {
    Device result;
    require(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                              D3D11_SDK_VERSION, &result.device, nullptr, &result.context),
            "D3D11CreateDevice");
    ComPtr<ID3D11Multithread> threads;
    require(result.context.As(&threads), "ID3D11Multithread");
    threads->SetMultithreadProtected(TRUE);
    return result;
}

}  // namespace snip::graphics
