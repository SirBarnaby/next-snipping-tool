#pragma once

#include "Timing.h"

#include <d3d11.h>
#include <dxgi1_6.h>
#include <initguid.h>
#include <powrprof.h>
#include <wrl/client.h>
#include <wtsapi32.h>

#include <stdexcept>

// Reading the screen through Desktop Duplication, shared by the probes.
namespace probe {

using Microsoft::WRL::ComPtr;

inline void require(HRESULT result, const char* step) {
    if (FAILED(result)) {
        char text[96];
        std::snprintf(text, sizeof text, "%s failed: 0x%08lX", step, static_cast<unsigned long>(result));
        throw std::runtime_error(text);
    }
}

struct Screen {
    ComPtr<IDXGIOutput1> output;
    DXGI_OUTPUT_DESC desc{};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;

    [[nodiscard]] UINT width() const {
        return static_cast<UINT>(desc.DesktopCoordinates.right - desc.DesktopCoordinates.left);
    }
    [[nodiscard]] UINT height() const {
        return static_cast<UINT>(desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top);
    }
};

// Measurements mean nothing while the PC is locked or its display is off.
inline void requireVisibleDesktop() {
    // The input desktop can't tell: behind the lock screen it is still the usual one.
    WTSINFOEXW* session = nullptr;
    DWORD size = 0;
    if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx,
                                    reinterpret_cast<LPWSTR*>(&session), &size)) {
        const bool locked = session->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
        WTSFreeMemory(session);
        if (locked) {
            throw std::runtime_error("the PC is locked, so nothing can be measured");
        }
    }

    DWORD display = 1;
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS tell{
        [](PVOID context, ULONG, PVOID setting) -> ULONG {
            *static_cast<DWORD*>(context) = *reinterpret_cast<DWORD*>(static_cast<POWERBROADCAST_SETTING*>(setting)->Data);
            return ERROR_SUCCESS;
        },
        &display};
    HPOWERNOTIFY registration = nullptr;
    // Windows calls back with the present state before this returns or shortly after.
    if (PowerSettingRegisterNotification(&GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_CALLBACK, &tell, &registration) ==
        ERROR_SUCCESS) {
        Sleep(50);
        PowerSettingUnregisterNotification(registration);
    }
    if (display == 0) {
        throw std::runtime_error("the display is off, so nothing can be measured");
    }
}

// The first attached output, with a device on the adapter that drives it.
inline Screen openScreen(bool evenIfUnseen = false) {
    if (!evenIfUnseen) {
        requireVisibleDesktop();
    }
    ComPtr<IDXGIFactory1> factory;
    require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) == S_OK; ++a) {
        ComPtr<IDXGIOutput> output;
        if (adapter->EnumOutputs(0, &output) != S_OK) {
            continue;
        }
        Screen screen;
        require(output.As(&screen.output), "IDXGIOutput1");
        require(output->GetDesc(&screen.desc), "GetDesc");
        DXGI_ADAPTER_DESC1 adapterDesc{};
        require(adapter->GetDesc1(&adapterDesc), "GetDesc1");
        const auto start = ticks();
        require(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                  nullptr, 0, D3D11_SDK_VERSION, &screen.device, nullptr, &screen.context),
                "D3D11CreateDevice");
        std::printf("adapter: %ls, device created in %.2f ms\n", adapterDesc.Description, toMs(ticks() - start));
        DEVMODEW mode{};
        mode.dmSize = sizeof mode;
        if (EnumDisplaySettingsW(screen.desc.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) {
            std::printf("screen: %lu x %lu at %lu Hz\n", mode.dmPelsWidth, mode.dmPelsHeight, mode.dmDisplayFrequency);
        }
        return screen;
    }
    throw std::runtime_error("no screen is attached to a graphics adapter");
}

inline ComPtr<IDXGIOutputDuplication> duplicate(const Screen& screen) {
    ComPtr<IDXGIOutputDuplication> duplication;
    require(screen.output->DuplicateOutput(screen.device.Get(), &duplication), "DuplicateOutput");
    return duplication;
}

inline void waitForGpu(const Screen& screen) {
    ComPtr<ID3D11Query> done;
    const D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
    require(screen.device->CreateQuery(&desc, &done), "CreateQuery");
    screen.context->End(done.Get());
    screen.context->Flush();
    HRESULT state = S_FALSE;
    while ((state = screen.context->GetData(done.Get(), nullptr, 0, 0)) == S_FALSE) {
        YieldProcessor();
    }
    require(state, "waiting for the graphics chip");
}

// A texture for desktop pixels. Readable ones can be mapped from system memory.
inline ComPtr<ID3D11Texture2D> makeTexture(const Screen& screen, UINT width, UINT height, bool readable) {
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
    require(screen.device->CreateTexture2D(&desc, nullptr, &texture), "CreateTexture2D");
    return texture;
}

// One frame of a duplication, given back when it goes out of scope.
class Frame {
public:
    Frame(IDXGIOutputDuplication* duplication, UINT timeoutMs) : duplication_(duplication) {
        ComPtr<IDXGIResource> resource;
        const HRESULT got = duplication->AcquireNextFrame(timeoutMs, &info_, &resource);
        if (got == DXGI_ERROR_WAIT_TIMEOUT) {
            duplication_ = nullptr;
            return;
        }
        require(got, "AcquireNextFrame");
        // From here on the frame is held, so a failure must give it back.
        const HRESULT asTexture = resource.As(&texture_);
        if (FAILED(asTexture)) {
            duplication_->ReleaseFrame();
            require(asTexture, "frame texture");
        }
    }
    ~Frame() {
        if (duplication_) {
            texture_.Reset();
            duplication_->ReleaseFrame();
        }
    }
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;

    [[nodiscard]] bool arrived() const { return duplication_ != nullptr; }
    // False for pointer moves and for the empty first frame of a new duplication.
    [[nodiscard]] bool hasNewPicture() const { return arrived() && info_.LastPresentTime.QuadPart != 0; }
    [[nodiscard]] std::int64_t presentedAt() const { return info_.LastPresentTime.QuadPart; }
    [[nodiscard]] ID3D11Texture2D* texture() const { return texture_.Get(); }

private:
    IDXGIOutputDuplication* duplication_;
    DXGI_OUTDUPL_FRAME_INFO info_{};
    ComPtr<ID3D11Texture2D> texture_;
};

}  // namespace probe
