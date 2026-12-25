// What Windows says about each screen, and what the pictures that it hands out look like. A red window
// lies in the upper left corner of the screen, 300 pixels wide and 100 high.
#include <windows.h>

#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>

using Microsoft::WRL::ComPtr;

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ComPtr<IDXGIFactory1> factory;
    CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) == S_OK; ++a) {
        DXGI_ADAPTER_DESC1 about{};
        adapter->GetDesc1(&about);
        std::printf("adapter %u: %ls\n", a, about.Description);
        ComPtr<IDXGIOutput> output;
        for (UINT o = 0; adapter->EnumOutputs(o, output.ReleaseAndGetAddressOf()) == S_OK; ++o) {
            DXGI_OUTPUT_DESC desc{};
            output->GetDesc(&desc);
            const RECT& at = desc.DesktopCoordinates;
            DEVMODEW mode{};
            mode.dmSize = sizeof mode;
            EnumDisplaySettingsW(desc.DeviceName, ENUM_CURRENT_SETTINGS, &mode);
            std::printf("  %ls: %ld, %ld to %ld, %ld, rotation %d; the settings say %lu x %lu, orientation %lu\n", desc.DeviceName, at.left,
                        at.top, at.right, at.bottom, desc.Rotation, mode.dmPelsWidth, mode.dmPelsHeight, mode.dmDisplayOrientation);
            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11DeviceContext> context;
            HRESULT got = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                            D3D11_SDK_VERSION, &device, nullptr, &context);
            ComPtr<IDXGIOutput1> one;
            output.As(&one);
            HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Static", L"", WS_POPUP | WS_VISIBLE, at.left,
                                          at.top, 300, 100, nullptr, nullptr, nullptr, nullptr);
            for (int way = 0; way < 2; ++way) {
                ComPtr<IDXGIOutputDuplication> duplication;
                if (way == 0) {
                    got = one->DuplicateOutput(device.Get(), &duplication);
                } else {
                    ComPtr<IDXGIOutput5> five;
                    output.As(&five);
                    const DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM;
                    got = five ? five->DuplicateOutput1(device.Get(), 0, 1, &format, &duplication) : E_NOINTERFACE;
                }
                std::printf("    %s: 0x%08lX\n", way == 0 ? "DuplicateOutput" : "DuplicateOutput1", static_cast<unsigned long>(got));
                if (FAILED(got)) {
                    continue;
                }
                DXGI_OUTDUPL_DESC out{};
                duplication->GetDesc(&out);
                std::printf("      mode %u x %u, rotation %d, in memory %d\n", out.ModeDesc.Width, out.ModeDesc.Height, out.Rotation,
                            out.DesktopImageInSystemMemory);
                int pictures = 0;
                for (int i = 0; i < 40 && pictures < 3; ++i) {
                    for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) {
                        DispatchMessageW(&message);
                    }
                    HDC paper = GetDC(window);
                    const RECT all{0, 0, 300, 100};
                    HBRUSH red = CreateSolidBrush(RGB(255, i % 2, 0));
                    FillRect(paper, &all, red);
                    DeleteObject(red);
                    ReleaseDC(window, paper);
                    DXGI_OUTDUPL_FRAME_INFO info{};
                    ComPtr<IDXGIResource> resource;
                    got = duplication->AcquireNextFrame(200, &info, &resource);
                    if (FAILED(got)) {
                        std::printf("      AcquireNextFrame: 0x%08lX\n", static_cast<unsigned long>(got));
                        if (got != DXGI_ERROR_WAIT_TIMEOUT) {
                            break;
                        }
                        continue;
                    }
                    if (info.LastPresentTime.QuadPart != 0) {
                        ++pictures;
                        ComPtr<ID3D11Texture2D> picture;
                        resource.As(&picture);
                        D3D11_TEXTURE2D_DESC size{};
                        picture->GetDesc(&size);
                        D3D11_TEXTURE2D_DESC copy = size;
                        copy.Usage = D3D11_USAGE_STAGING;
                        copy.BindFlags = 0;
                        copy.MiscFlags = 0;
                        copy.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                        ComPtr<ID3D11Texture2D> readable;
                        device->CreateTexture2D(&copy, nullptr, &readable);
                        context->CopyResource(readable.Get(), picture.Get());
                        D3D11_MAPPED_SUBRESOURCE rows{};
                        context->Map(readable.Get(), 0, D3D11_MAP_READ, 0, &rows);
                        int left = 99999, top = 99999, right = -1, bottom = -1;
                        for (int y = 0; y < static_cast<int>(size.Height); ++y) {
                            const auto* const row = reinterpret_cast<const unsigned*>(static_cast<const char*>(rows.pData) + rows.RowPitch * y);
                            for (int x = 0; x < static_cast<int>(size.Width); ++x) {
                                if ((row[x] & 0xFF0000) == 0xFF0000 && (row[x] & 0xFF00) < 0x300 && (row[x] & 0xFF) == 0) {
                                    left = std::min(left, x), top = std::min(top, y), right = std::max(right, x + 1), bottom = std::max(bottom, y + 1);
                                }
                            }
                        }
                        context->Unmap(readable.Get(), 0);
                        std::printf("      a picture of %u x %u, format %d, the red window at %d, %d to %d, %d\n", size.Width, size.Height,
                                    size.Format, left, top, right, bottom);
                    }
                    duplication->ReleaseFrame();
                }
            }
            DestroyWindow(window);
        }
    }
    return 0;
}
