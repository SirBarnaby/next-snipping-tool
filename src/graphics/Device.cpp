#include "graphics/Device.h"

#include <d3d11_4.h>

#include <system_error>
#include <thread>
#include <utility>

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

void DeviceAhead::begin() {
    std::packaged_task<Device()> making([] { return createDevice(); });
    coming_ = making.get_future();
    // On its own, so that nobody has to wait who no longer wants it.
    std::thread(std::move(making)).detach();
}

const Device& DeviceAhead::get(std::optional<std::chrono::milliseconds> longest) {
    if (!device_) {
        if (!coming_.valid()) {
            begin();  // it failed the last time
        }
        if (longest && coming_.wait_for(*longest) != std::future_status::ready) {
            throw std::system_error(std::make_error_code(std::errc::timed_out));
        }
        device_ = coming_.get();
    }
    return *device_;
}

namespace {

D3D11_TEXTURE2D_DESC pixelsOfTheScreen(UINT width, UINT height) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc = {1, 0};
    return desc;
}

ComPtr<ID3D11Texture2D> make(const Device& device, const D3D11_TEXTURE2D_DESC& desc) {
    ComPtr<ID3D11Texture2D> texture;
    require(device.device->CreateTexture2D(&desc, nullptr, &texture), "CreateTexture2D");
    return texture;
}

}  // namespace

ComPtr<ID3D11Texture2D> makeTexture(const Device& device, UINT width, UINT height, bool readable) {
    D3D11_TEXTURE2D_DESC desc = pixelsOfTheScreen(width, height);
    desc.Usage = readable ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
    desc.BindFlags = readable ? 0 : D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = readable ? D3D11_CPU_ACCESS_READ : 0;
    return make(device, desc);
}

ComPtr<ID3D11Texture2D> makeTarget(const Device& device, UINT width, UINT height) {
    D3D11_TEXTURE2D_DESC desc = pixelsOfTheScreen(width, height);
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    return make(device, desc);
}

}  // namespace snip::graphics
