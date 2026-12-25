#pragma once

#include "MovingClip.h"

#include "graphics/Device.h"

#include <windows.h>

#include <dcomp.h>
#include <dwmapi.h>
#include <dxgi1_3.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <thread>

namespace probe {

// Shows pictures one after the other, each as a whole. Drawing into a window with GDI isn't enough for
// that: when something that lay over a part of the window moves, Windows shows that part anew, and with it
// whatever has been drawn there by then of the next picture.
//
// The window is above all others, never takes the focus or a click, and isn't on the taskbar.
class PictureWindow {
public:
    PictureWindow(const wchar_t* name, const snip::Point& at, int width, int height, bool isUnseen) : width_(width) {
        using snip::require;
        WNDCLASSW description{};
        description.lpfnWndProc = [](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
            return message == WM_NCHITTEST ? HTTRANSPARENT : DefWindowProcW(window, message, wide, data);
        };
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = name;
        RegisterClassW(&description);
        window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP,
                                  name, L"", WS_POPUP, at.x, at.y, width, height, nullptr, nullptr, description.hInstance, nullptr);
        if (!window_) {
            throw std::runtime_error("the window for the clip");
        }
        if (isUnseen) {
            const BOOL yes = TRUE;
            DwmSetWindowAttribute(window_, DWMWA_CLOAK, &yes, sizeof yes);
        }
        SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);

        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        require(chip_.device.As(&dxgi), "IDXGIDevice");
        require(dxgi->GetAdapter(&adapter), "GetAdapter");
        require(adapter->GetParent(IID_PPV_ARGS(&factory)), "IDXGIFactory2");
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc = {1, 0};
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        require(factory->CreateSwapChainForComposition(chip_.device.Get(), &desc, nullptr, &chain_), "CreateSwapChainForComposition");
        require(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&composition_)), "DCompositionCreateDevice");
        require(composition_->CreateTargetForHwnd(window_, TRUE, &target_), "CreateTargetForHwnd");
        require(composition_->CreateVisual(&visual_), "CreateVisual");
        require(visual_->SetContent(chain_.Get()), "SetContent");
        require(target_->SetRoot(visual_.Get()), "SetRoot");
        require(composition_->Commit(), "Commit");
        ShowWindow(window_, SW_SHOWNOACTIVATE);
    }
    ~PictureWindow() { DestroyWindow(window_); }
    PictureWindow(const PictureWindow&) = delete;
    PictureWindow& operator=(const PictureWindow&) = delete;

    // Returns when the screen has shown it.
    void show(const Image& picture) const {
        ComPtr<ID3D11Texture2D> buffer;
        snip::require(chain_->GetBuffer(0, IID_PPV_ARGS(&buffer)), "GetBuffer");
        chip_.context->UpdateSubresource(buffer.Get(), 0, nullptr, picture.pixels().data(), static_cast<UINT>(width_) * 4, 0);
        snip::require(chain_->Present(0, 0), "Present");
        DwmFlush();
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    }

private:
    int width_;
    HWND window_ = nullptr;
    snip::graphics::Device chip_ = snip::graphics::createDevice();
    ComPtr<IDXGISwapChain1> chain_;
    ComPtr<IDCompositionDevice> composition_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> visual_;
};

// Unseen, it does everything else as well. Without a corner it is at the lower right.
inline int showMovingClip(bool isUnseen, std::chrono::seconds lasts = ClipLasts, std::optional<snip::Point> corner = std::nullopt) {
    std::thread([lasts] {
        std::this_thread::sleep_for(lasts);
        ExitProcess(0);
    }).detach();

    const Image photo = photoForClip();
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const snip::Point at = corner.value_or(snip::Point{work.right - ClipWidth - 16, work.bottom - ClipHeight - 16});
    const PictureWindow window(ClipWindow, at, ClipWidth, ClipHeight, isUnseen);

    Image picture(ClipWidth, ClipHeight);
    const auto start = snip::now();
    int frames = 0;
    while (snip::now() - start < lasts - std::chrono::milliseconds(500)) {
        paintClip(picture, 0, 0, photo, frames, snip::now());
        window.show(picture);
        ++frames;
    }
    const std::chrono::duration<double> took = snip::now() - start;
    std::printf("moving clip: %d pictures in %.1f s, %.1f a second\n", frames, took.count(), frames / took.count());
    std::fflush(stdout);
    return 0;
}

}  // namespace probe
