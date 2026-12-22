// How do we follow the screen on Windows 10, and how soon does a change show?
//
// DCompositionWaitForCompositorClock needs Windows 11, so this compares what
// Windows 10 has: DwmFlush, IDXGIOutput::WaitForVBlank and a waitable swap
// chain. Then it times how long a ready-made window takes to reach the desktop
// picture for each way of revealing it.
//
// Shows a small colored square in the lower right for a few seconds. It never
// takes focus or input.

#include "Desktop.h"

#include <dcomp.h>
#include <dwmapi.h>

#include <array>
#include <functional>
#include <random>

using probe::ComPtr;
using probe::Frame;
using probe::require;
using probe::Samples;
using probe::Screen;
using probe::ticks;
using probe::toMs;

namespace {

constexpr UINT Side = 64;
constexpr std::uint32_t SquareBgr = 0x0CC85A;

void pump() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageW(&message);
    }
}

DWM_TIMING_INFO compositionTiming() {
    DWM_TIMING_INFO info{};
    info.cbSize = sizeof info;
    require(DwmGetCompositionTimingInfo(nullptr, &info), "DwmGetCompositionTimingInfo");
    return info;
}

// A square that is always there and only has to be filled, uncloaked or shown.
class Square {
public:
    explicit Square(const Screen& screen) : screen_(screen) {
        WNDCLASSW description{};
        description.lpfnWndProc = DefWindowProcW;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = L"ProbeFrameSquare";
        RegisterClassW(&description);
        const RECT& area = screen.desc.DesktopCoordinates;
        place_ = {area.right - 200, area.bottom - 200};
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT |
                                      WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED,
                                  description.lpszClassName, L"", WS_POPUP, place_.x, place_.y, Side, Side, nullptr,
                                  nullptr, description.hInstance, nullptr);
        if (!window_) {
            throw std::runtime_error("CreateWindowEx failed");
        }
        SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
        const BOOL still = TRUE;
        DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &still, sizeof still);

        ComPtr<IDXGIDevice> dxgi;
        require(screen.device.As(&dxgi), "IDXGIDevice");
        ComPtr<IDXGIAdapter> adapter;
        require(dxgi->GetAdapter(&adapter), "GetAdapter");
        ComPtr<IDXGIFactory2> factory;
        require(adapter->GetParent(IID_PPV_ARGS(&factory)), "IDXGIFactory2");
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = Side;
        desc.Height = Side;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc = {1, 0};
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        ComPtr<IDXGISwapChain1> chain;
        require(factory->CreateSwapChainForComposition(screen.device.Get(), &desc, nullptr, &chain),
                "CreateSwapChainForComposition");
        require(chain.As(&chain_), "IDXGISwapChain2");
        require(chain_->SetMaximumFrameLatency(1), "SetMaximumFrameLatency");
        ready_ = chain_->GetFrameLatencyWaitableObject();

        require(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&composition_)), "DCompositionCreateDevice");
        require(composition_->CreateTargetForHwnd(window_, TRUE, &target_), "CreateTargetForHwnd");
        require(composition_->CreateVisual(&visual_), "CreateVisual");
        require(visual_->SetContent(chain_.Get()), "SetContent");
        present();
        present();
        fill(true);
    }
    ~Square() {
        CloseHandle(ready_);
        DestroyWindow(window_);
    }
    Square(const Square&) = delete;
    Square& operator=(const Square&) = delete;

    void present() const {
        ComPtr<ID3D11Texture2D> buffer;
        require(chain_->GetBuffer(0, IID_PPV_ARGS(&buffer)), "GetBuffer");
        std::array<std::uint32_t, Side * Side> pixels;
        pixels.fill(0xFF000000u | SquareBgr);
        screen_.context->UpdateSubresource(buffer.Get(), 0, nullptr, pixels.data(), Side * 4, 0);
        require(chain_->Present(1, 0), "Present");
    }
    void waitUntilReady() const { WaitForSingleObject(ready_, 1000); }

    void fill(bool filled) const {
        require(target_->SetRoot(filled ? visual_.Get() : nullptr), "SetRoot");
        require(composition_->Commit(), "Commit");
    }
    void cloak(bool cloaked) const {
        const BOOL value = cloaked;
        require(DwmSetWindowAttribute(window_, DWMWA_CLOAK, &value, sizeof value), "DWMWA_CLOAK");
    }
    void show(bool shown) const { ShowWindow(window_, shown ? SW_SHOWNOACTIVATE : SW_HIDE); }

    // Whether the square is in this picture of the screen.
    [[nodiscard]] bool isIn(ID3D11Texture2D* picture, ID3D11Texture2D* pixel) const {
        const auto x = static_cast<UINT>(place_.x - screen_.desc.DesktopCoordinates.left) + Side / 2;
        const auto y = static_cast<UINT>(place_.y - screen_.desc.DesktopCoordinates.top) + Side / 2;
        const D3D11_BOX box{x, y, 0, x + 1, y + 1, 1};
        screen_.context->CopySubresourceRegion(pixel, 0, 0, 0, 0, picture, 0, &box);
        D3D11_MAPPED_SUBRESOURCE map{};
        require(screen_.context->Map(pixel, 0, D3D11_MAP_READ, 0, &map), "Map");
        const bool found = (*static_cast<const std::uint32_t*>(map.pData) & 0xFFFFFF) == SquareBgr;
        screen_.context->Unmap(pixel, 0);
        return found;
    }

private:
    const Screen& screen_;
    HWND window_ = nullptr;
    POINT place_{};
    HANDLE ready_ = nullptr;
    ComPtr<IDXGISwapChain2> chain_;
    ComPtr<IDCompositionDevice> composition_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> visual_;
};

// Waits a few hundred times and compares each return with the screen's redraws.
void timeWait(const char* name, const std::function<void()>& wait) {
    const std::string gapName = std::string(name) + ": between returns";
    const std::string phaseName = std::string(name) + ": after the redraw";
    Samples gap(gapName.c_str());
    Samples phase(phaseName.c_str());
    int missed = 0;
    const DWM_TIMING_INFO timing = compositionTiming();
    const auto period = static_cast<std::int64_t>(timing.qpcRefreshPeriod);
    wait();
    std::int64_t last = ticks();
    for (int i = 0; i < 300; ++i) {
        wait();
        const std::int64_t now = ticks();
        gap.add(toMs(now - last));
        missed += now - last > period * 3 / 2 ? 1 : 0;
        const std::int64_t since = now - static_cast<std::int64_t>(compositionTiming().qpcVBlank);
        phase.add(toMs((since % period + period) % period));
        last = now;
        pump();
    }
    gap.print();
    phase.print();
    std::printf("    redraws missed: %d of 300\n", missed);
}

// From the call that reveals the square to the desktop picture that has it.
void timeReveal(const Screen& screen, const Square& square, const char* name, const std::function<void(bool)>& reveal) {
    const std::string callName = std::string(name) + ": the call";
    const std::string shownName = std::string(name) + ": call to picture";
    Samples call(callName.c_str());
    Samples shown(shownName.c_str());
    const auto pixel = probe::makeTexture(screen, 1, 1, true);
    const auto duplication = probe::duplicate(screen);
    std::minstd_rand random{1};
    std::uniform_int_distribution<DWORD> pause{40, 65};
    int never = 0;

    for (int run = 0; run < 100; ++run) {
        reveal(false);
        pump();
        for (const auto start = ticks(), length = std::int64_t{pause(random)}; toMs(ticks() - start) < length;) {
            const Frame frame(duplication.Get(), 5);
        }
        const auto start = ticks();
        reveal(true);
        call.add(toMs(ticks() - start));
        pump();
        bool found = false;
        while (!found && toMs(ticks() - start) < 300) {
            const Frame frame(duplication.Get(), 20);
            found = frame.hasNewPicture() && square.isIn(frame.texture(), pixel.Get());
            if (found) {
                shown.add(toMs(frame.presentedAt() - start));
            }
        }
        never += found ? 0 : 1;
    }
    call.print();
    shown.print();
    if (never != 0) {
        std::printf("    never seen: %d of 100\n", never);
    }
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        const Screen screen = probe::openScreen();
        const DWM_TIMING_INFO timing = compositionTiming();
        std::printf("Windows redraws every %.3f ms\n", toMs(static_cast<std::int64_t>(timing.qpcRefreshPeriod)));
        const Square square(screen);
        square.show(true);
        pump();
        timeWait("DwmFlush", [] { require(DwmFlush(), "DwmFlush"); });
        timeWait("WaitForVBlank", [&] { require(screen.output->WaitForVBlank(), "WaitForVBlank"); });
        timeWait("waitable swap chain", [&] {
            square.waitUntilReady();
            square.present();
        });
        timeReveal(screen, square, "fill", [&](bool on) { square.fill(on); });
        square.fill(true);
        timeReveal(screen, square, "uncloak", [&](bool on) { square.cloak(!on); });
        square.cloak(false);
        timeReveal(screen, square, "ShowWindow", [&](bool on) { square.show(on); });
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
