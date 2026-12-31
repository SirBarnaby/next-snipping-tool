#pragma once

#include "win/Com.h"

#include <d3d11.h>

#include <chrono>
#include <future>
#include <optional>

namespace snip::graphics {

// The graphics chip that drives a screen. The context may be used from several threads.
struct Device {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
};

// Without an adapter, the one that Windows prefers.
[[nodiscard]] Device createDevice(IDXGIAdapter* adapter = nullptr);

// One that is made on another thread, for what moves as soon as somebody presses it. Making one takes about 25 ms, and
// it takes memory. So whoever may need it soon keeps one of these for as long as that is so.
class DeviceAhead {
public:
    DeviceAhead() { begin(); }
    // Waits for it if it isn't there yet, maybe only so long. Throws std::system_error if there is none then.
    [[nodiscard]] const Device& get(std::optional<std::chrono::milliseconds> longest = std::nullopt);

private:
    void begin();

    std::future<Device> coming_;
    std::optional<Device> device_;
};

// A texture for pixels of the screen. Readable ones can be brought into memory, the others drawn.
[[nodiscard]] ComPtr<ID3D11Texture2D> makeTexture(const Device& device, UINT width, UINT height, bool readable);
// One that is drawn too, but that something is drawn into first.
[[nodiscard]] ComPtr<ID3D11Texture2D> makeTarget(const Device& device, UINT width, UINT height);

}  // namespace snip::graphics
