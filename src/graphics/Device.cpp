#include "graphics/Device.h"

#include <d3d11_4.h>

namespace snip::graphics {

Device createDevice(IDXGIAdapter* adapter) {
    Device result;
    require(D3D11CreateDevice(adapter, adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr,
                              D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &result.device, nullptr, &result.context),
            "D3D11CreateDevice");
    ComPtr<ID3D11Multithread> threads;
    require(result.context.As(&threads), "ID3D11Multithread");
    threads->SetMultithreadProtected(TRUE);
    return result;
}

ComPtr<ID3D11Texture2D> makeTexture(const Device& device, UINT width, UINT height, bool readable) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc = {1, 0};
    desc.Usage = readable ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
    desc.BindFlags = readable ? 0 : D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = readable ? D3D11_CPU_ACCESS_READ : 0;
    ComPtr<ID3D11Texture2D> texture;
    require(device.device->CreateTexture2D(&desc, nullptr, &texture), "CreateTexture2D");
    return texture;
}

}  // namespace snip::graphics
