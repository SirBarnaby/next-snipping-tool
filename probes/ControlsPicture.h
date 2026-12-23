#pragma once

#include "controls/ControlsWindow.h"

#include "Picture.h"

#include <dwmapi.h>

#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

// A picture of a window with Windows' own controls, which never has to reach the screen for it.
namespace probe {

// An unseen window is cloaked, and Windows doesn't always draw those. So it goes beside all screens,
// where it is drawn and still nobody sees it.
inline void putBesideTheScreens(HWND window) {
    const int left = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 200;
    SetWindowPos(window, nullptr, left, GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT place{};
    if (GetWindowRect(window, &place) && !MonitorFromRect(&place, MONITOR_DEFAULTTONULL)) {
        const BOOL no = FALSE;
        DwmSetWindowAttribute(window, DWMWA_CLOAK, &no, sizeof no);
    }
}

// The window has to go on meanwhile, because the controls do their work on this thread.
template <typename Operation>
void waitFor(snip::controls::ControlsWindow& window, const Operation& operation) {
    const auto start = ticks();
    while (operation.Status() == winrt::Windows::Foundation::AsyncStatus::Started && window.step(20)) {
        if (toMs(ticks() - start) > 5000) {
            throw std::runtime_error("the controls don't draw themselves, as when the display is off");
        }
    }
}

// As Windows puts the window together, with its title bar.
inline void saveWindow(HWND window, const wchar_t* path) {
    RECT place{};
    GetWindowRect(window, &place);
    const int width = place.right - place.left;
    const int height = place.bottom - place.top;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HDC const memory = CreateCompatibleDC(nullptr);
    HBITMAP const bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ const before = SelectObject(memory, bitmap);
    const BOOL isPrinted = PrintWindow(window, memory, PW_RENDERFULLCONTENT);
    GdiFlush();
    const auto factory = pictureFactory();
    ComPtr<IWICBitmap> picture;
    const HRESULT made = factory->CreateBitmapFromMemory(static_cast<UINT>(width), static_cast<UINT>(height),
                                                         GUID_WICPixelFormat32bppBGR, static_cast<UINT>(width) * 4,
                                                         static_cast<UINT>(width * height * 4), static_cast<BYTE*>(bits), &picture);
    SelectObject(memory, before);
    DeleteObject(bitmap);
    DeleteDC(memory);
    if (!isPrinted) {
        throw std::runtime_error("the window doesn't draw itself");
    }
    require(made, "WIC bitmap");
    savePng(*factory.Get(), *picture.Get(), path);
}

// What is in the window, without its title bar.
inline void saveContent(snip::controls::ControlsWindow& window, const wchar_t* path) {
    winrt::Windows::UI::Xaml::Media::Imaging::RenderTargetBitmap bitmap;
    const auto drawing = bitmap.RenderAsync(window.root());
    waitFor(window, drawing);
    drawing.GetResults();
    const auto reading = bitmap.GetPixelsAsync();
    waitFor(window, reading);
    const auto pixels = reading.GetResults();
    const auto width = static_cast<UINT>(bitmap.PixelWidth());
    const auto height = static_cast<UINT>(bitmap.PixelHeight());
    std::printf("picture: %u x %u\n", width, height);
    const auto factory = pictureFactory();
    ComPtr<IWICBitmap> picture;
    require(factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppPBGRA, width * 4, pixels.Length(),
                                            pixels.data(), &picture),
            "WIC bitmap");
    savePng(*factory.Get(), *picture.Get(), path);
}

inline void saveControls(snip::controls::ControlsWindow& window, const wchar_t* path) {
    putBesideTheScreens(window.window());
    saveContent(window, path);
}

}  // namespace probe
