// What a new desktop duplication says about the pointer in its first frames, on every screen.
#include "Hands.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <chrono>
#include <cstdio>
#include <vector>

using namespace probe;
using Microsoft::WRL::ComPtr;

namespace {

struct Output {
    ComPtr<IDXGIOutput1> output;
    DXGI_OUTPUT_DESC about{};
    ComPtr<ID3D11Device> device;
};

std::vector<Output> outputs() {
    std::vector<Output> all;
    ComPtr<IDXGIFactory1> factory;
    CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) == S_OK; ++a) {
        ComPtr<IDXGIOutput> output;
        for (UINT o = 0; adapter->EnumOutputs(o, output.ReleaseAndGetAddressOf()) == S_OK; ++o) {
            Output each;
            output.As(&each.output);
            output->GetDesc(&each.about);
            const HRESULT made = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                                   D3D11_SDK_VERSION, &each.device, nullptr, nullptr);
            DXGI_ADAPTER_DESC1 its{};
            adapter->GetDesc1(&its);
            std::printf("%ls on %ls, %ld to %ld, device 0x%08lX\n", each.about.DeviceName, its.Description, each.about.DesktopCoordinates.left,
                        each.about.DesktopCoordinates.right, static_cast<unsigned long>(made));
            all.push_back(each);
        }
    }
    return all;
}

void look(const Output& screen, int longestMs) {
    ComPtr<IDXGIOutputDuplication> duplication;
    const auto began = std::chrono::steady_clock::now();
    const auto since = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(); };
    if (const HRESULT got = screen.output->DuplicateOutput(screen.device.Get(), &duplication); FAILED(got)) {
        std::printf("  no duplication: 0x%08lX\n", static_cast<unsigned long>(got));
        return;
    }
    std::printf("  a new duplication after %.1f ms\n", since());
    int frames = 0;
    while (since() < longestMs && frames < 8) {
        DXGI_OUTDUPL_FRAME_INFO info{};
        ComPtr<IDXGIResource> resource;
        const HRESULT got = duplication->AcquireNextFrame(0, &info, &resource);
        if (got == DXGI_ERROR_WAIT_TIMEOUT) {
            Sleep(1);
            continue;
        }
        if (FAILED(got)) {
            std::printf("    0x%08lX\n", static_cast<unsigned long>(got));
            return;
        }
        std::printf("    %5.1f ms: %s, pointer told %s, visible %d at %ld, %ld, shape %u bytes\n", since(), info.LastPresentTime.QuadPart ? "picture" : "no picture",
                    info.LastMouseUpdateTime.QuadPart ? "yes" : "no", info.PointerPosition.Visible, info.PointerPosition.Position.x,
                    info.PointerPosition.Position.y, info.PointerShapeBufferSize);
        ++frames;
        duplication->ReleaseFrame();
    }
}

void lookAtAll(const std::vector<Output>& all, const char* what) {
    CURSORINFO cursor{.cbSize = sizeof cursor};
    GetCursorInfo(&cursor);
    std::printf("== %s, the pointer is at %ld, %ld, flags %lu\n", what, cursor.ptScreenPos.x, cursor.ptScreenPos.y, cursor.flags);
    for (const Output& each : all) {
        std::printf(" %ls\n", each.about.DeviceName);
        for (int i = 0; i < 3; ++i) {
            look(each, 150);
            Sleep(300);
        }
    }
    std::fflush(stdout);
}

}  // namespace

int main() {
    if (!mayPlayAPerson()) {
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto all = outputs();
    for (const Output& each : all) {
        const RECT& at = each.about.DesktopCoordinates;
        glideTo({(at.left + at.right) / 2, (at.top + at.bottom) / 2});
        Sleep(5000);
        lookAtAll(all, "at rest for five seconds");
    }
    if (!all.empty()) {
        const RECT& at = all.front().about.DesktopCoordinates;
        glideTo({(at.left + at.right) / 2, (at.top + at.bottom) / 2});
        SystemParametersInfoW(SPI_SETMOUSETRAILS, 7, nullptr, SPIF_SENDCHANGE);
        Sleep(3000);
        lookAtAll(all, "with trails");
        SystemParametersInfoW(SPI_SETMOUSETRAILS, 0, nullptr, SPIF_SENDCHANGE);
        Sleep(1000);
    }
    return 0;
}
