// Times reading the screen, without showing a window or keeping a picture.
//
// Questions it answers:
//  - What does a new desktop duplication cost, and does its first frame arrive
//    at once with the whole desktop, even when nothing on screen moves?
//  - What does the same picture cost through GDI?
//  - What does it cost to bring the picture back to system memory?

#include "Timing.h"

#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdlib>
#include <stdexcept>
#include <string>

using Microsoft::WRL::ComPtr;
using probe::Samples;
using probe::ticks;
using probe::toMs;

namespace {

void require(HRESULT result, const char* step) {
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
};

// The first attached output, with a device on the adapter that drives it.
Screen openScreen() {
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
        require(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                  D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                  &screen.device, nullptr, &screen.context),
                "D3D11CreateDevice");
        std::printf("adapter: %ls, device created in %.2f ms\n", adapterDesc.Description, toMs(ticks() - start));
        return screen;
    }
    throw std::runtime_error("no screen is attached to a graphics adapter");
}

void waitForGpu(const Screen& screen) {
    ComPtr<ID3D11Query> done;
    const D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
    require(screen.device->CreateQuery(&desc, &done), "CreateQuery");
    screen.context->End(done.Get());
    screen.context->Flush();
    while (screen.context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) {
        YieldProcessor();
    }
}

ComPtr<ID3D11Texture2D> makeTexture(const Screen& screen, D3D11_TEXTURE2D_DESC desc, bool readable) {
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.SampleDesc = {1, 0};
    desc.MiscFlags = 0;
    desc.Usage = readable ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
    desc.BindFlags = readable ? 0 : D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = readable ? D3D11_CPU_ACCESS_READ : 0;
    ComPtr<ID3D11Texture2D> texture;
    require(screen.device->CreateTexture2D(&desc, nullptr, &texture), "CreateTexture2D");
    return texture;
}

// A picture that is one flat colour means the "first frame" had nothing in it.
bool hasPicture(const Screen& screen, ID3D11Texture2D* staging) {
    D3D11_TEXTURE2D_DESC desc{};
    staging->GetDesc(&desc);
    D3D11_MAPPED_SUBRESOURCE map{};
    require(screen.context->Map(staging, 0, D3D11_MAP_READ, 0, &map), "Map");
    const auto* base = static_cast<const std::byte*>(map.pData);
    const auto pixel = [&](UINT x, UINT y) {
        return *reinterpret_cast<const std::uint32_t*>(base + std::size_t{y} * map.RowPitch + std::size_t{x} * 4);
    };
    const std::uint32_t first = pixel(0, 0);
    bool varied = false;
    for (UINT y = 0; y < desc.Height && !varied; y += 7) {
        for (UINT x = 0; x < desc.Width && !varied; x += 7) {
            varied = pixel(x, y) != first;
        }
    }
    screen.context->Unmap(staging, 0);
    return varied;
}

struct Frame {
    ComPtr<ID3D11Texture2D> texture;
    DXGI_OUTDUPL_FRAME_INFO info{};
};

// Waits for one frame. Returns false when none came in time.
bool acquire(IDXGIOutputDuplication* duplication, UINT timeoutMs, Frame& frame) {
    ComPtr<IDXGIResource> resource;
    const HRESULT got = duplication->AcquireNextFrame(timeoutMs, &frame.info, &resource);
    if (got == DXGI_ERROR_WAIT_TIMEOUT) {
        return false;
    }
    require(got, "AcquireNextFrame");
    require(resource.As(&frame.texture), "frame texture");
    return true;
}

// The first frame of a new duplication can be empty, so this looks at the
// pixels of every frame until one holds a picture.
void timeNewDuplication(const Screen& screen, int runs) {
    Samples create("new duplication: DuplicateOutput");
    Samples first("new duplication: first frame, any");
    Samples real("new duplication: start to first real picture");
    Samples copy("copy on the GPU, finished");
    Samples back("read back to system memory");
    int firstEmpty = 0;
    int firstWithoutPresent = 0;
    int emptyWithPresent = 0;
    int never = 0;
    ComPtr<ID3D11Texture2D> kept;
    ComPtr<ID3D11Texture2D> staging;

    for (int run = 0; run < runs; ++run) {
        const auto start = ticks();
        ComPtr<IDXGIOutputDuplication> duplication;
        require(screen.output->DuplicateOutput(screen.device.Get(), &duplication), "DuplicateOutput");
        const auto created = ticks();
        create.add(toMs(created - start));

        bool found = false;
        std::int64_t checking = 0;  // time spent looking at pixels, not part of the result
        for (int number = 0; !found && toMs(ticks() - start) < 700; ++number) {
            Frame frame;
            if (!acquire(duplication.Get(), 300, frame)) {
                break;
            }
            const auto arrived = ticks();
            if (!kept) {
                D3D11_TEXTURE2D_DESC desc{};
                frame.texture->GetDesc(&desc);
                std::printf("frame: %u x %u, format %d\n", desc.Width, desc.Height, static_cast<int>(desc.Format));
                kept = makeTexture(screen, desc, false);
                staging = makeTexture(screen, desc, true);
            }
            screen.context->CopyResource(kept.Get(), frame.texture.Get());
            waitForGpu(screen);
            const auto copied = ticks();
            screen.context->CopyResource(staging.Get(), kept.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            require(screen.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "Map");
            screen.context->Unmap(staging.Get(), 0);
            const auto returned = ticks();
            found = hasPicture(screen, staging.Get());
            const bool presented = frame.info.LastPresentTime.QuadPart != 0;
            if (number == 0) {
                first.add(toMs(arrived - created));
                firstEmpty += found ? 0 : 1;
                firstWithoutPresent += presented ? 0 : 1;
            }
            emptyWithPresent += presented && !found ? 1 : 0;
            if (found) {
                real.add(toMs(copied - start - checking));
                copy.add(toMs(copied - arrived));
                back.add(toMs(returned - copied));
            }
            require(duplication->ReleaseFrame(), "ReleaseFrame");
            checking += ticks() - copied;
        }
        never += found ? 0 : 1;
        duplication.Reset();
        Sleep(20);
    }
    create.print();
    first.print();
    real.print();
    copy.print();
    back.print();
    std::printf("first frame empty: %d of %d, first frame marked 'no new image': %d\n", firstEmpty, runs,
                firstWithoutPresent);
    std::printf("frames marked as a new image but empty: %d, runs with no picture at all: %d\n", emptyWithPresent,
                never);
}

void timeOpenDuplication(const Screen& screen, int runs) {
    ComPtr<IDXGIOutputDuplication> duplication;
    require(screen.output->DuplicateOutput(screen.device.Get(), &duplication), "DuplicateOutput");
    Samples poll("open duplication: ask for the latest");
    int changed = 0;
    for (int run = 0; run < runs; ++run) {
        DXGI_OUTDUPL_FRAME_INFO info{};
        ComPtr<IDXGIResource> resource;
        const auto start = ticks();
        const HRESULT got = duplication->AcquireNextFrame(0, &info, &resource);
        poll.add(toMs(ticks() - start));
        if (got == S_OK) {
            changed += info.LastPresentTime.QuadPart != 0 ? 1 : 0;
            require(duplication->ReleaseFrame(), "ReleaseFrame");
        } else if (got != DXGI_ERROR_WAIT_TIMEOUT) {
            require(got, "AcquireNextFrame");
        }
        Sleep(16);
    }
    poll.print();
    std::printf("polls that found a changed screen: %d of %d\n", changed, runs);
}

void timeGdi(const DXGI_OUTPUT_DESC& desc, int runs) {
    const int width = desc.DesktopCoordinates.right - desc.DesktopCoordinates.left;
    const int height = desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top;
    HDC screenDc = GetDC(nullptr);
    HDC memoryDc = CreateCompatibleDC(screenDc);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screenDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!screenDc || !memoryDc || !bitmap) {
        throw std::runtime_error("GDI set-up failed");
    }
    HGDIOBJ previous = SelectObject(memoryDc, bitmap);
    Samples blit("GDI BitBlt to system memory");
    int failed = 0;
    for (int run = 0; run < runs; ++run) {
        const auto start = ticks();
        const BOOL ok = BitBlt(memoryDc, 0, 0, width, height, screenDc, desc.DesktopCoordinates.left,
                               desc.DesktopCoordinates.top, SRCCOPY);
        GdiFlush();
        blit.add(toMs(ticks() - start));
        failed += ok ? 0 : 1;
        Sleep(30);
    }
    blit.print();
    std::printf("BitBlt failures: %d\n", failed);
    SelectObject(memoryDc, previous);
    DeleteObject(bitmap);
    DeleteDC(memoryDc);
    ReleaseDC(nullptr, screenDc);
}

}  // namespace

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const int runs = argc > 1 ? std::max(1, std::atoi(argv[1])) : 60;
    try {
        const Screen screen = openScreen();
        timeNewDuplication(screen, runs);
        timeOpenDuplication(screen, runs);
        timeGdi(screen.desc, runs);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
