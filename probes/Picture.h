#pragma once

#include "Desktop.h"

#include <wincodec.h>

#include <vector>

// Pictures of our own windows, to compare with Windows' own by eye.
namespace probe {

// COM must be initialized.
inline ComPtr<IWICImagingFactory> pictureFactory() {
    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)),
            "WIC factory");
    return factory;
}

inline void savePng(IWICImagingFactory& factory, IWICBitmapSource& picture, const wchar_t* path) {
    ComPtr<IWICStream> stream;
    require(factory.CreateStream(&stream), "WIC stream");
    require(stream->InitializeFromFilename(path, GENERIC_WRITE), "opening the picture file");
    ComPtr<IWICBitmapEncoder> encoder;
    require(factory.CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "PNG encoder");
    require(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "PNG encoder set-up");
    ComPtr<IWICBitmapFrameEncode> frame;
    require(encoder->CreateNewFrame(&frame, nullptr), "PNG frame");
    require(frame->Initialize(nullptr), "PNG frame set-up");
    require(frame->WriteSource(&picture, nullptr), "PNG pixels");
    require(frame->Commit(), "PNG frame commit");
    require(encoder->Commit(), "PNG commit");
}

// Saves an area of the screen as PNG.
inline void saveScreenArea(const RECT& area, const wchar_t* path) {
    const int width = area.right - area.left;
    const int height = area.bottom - area.top;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    std::vector<BYTE> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    HDC desktop = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(desktop);
    HBITMAP bitmap = CreateCompatibleBitmap(desktop, width, height);
    HGDIOBJ previous = SelectObject(memory, bitmap);
    const BOOL copied = BitBlt(memory, 0, 0, width, height, desktop, area.left, area.top, SRCCOPY);
    SelectObject(memory, previous);
    const int lines = GetDIBits(memory, bitmap, 0, static_cast<UINT>(height), pixels.data(), &info, DIB_RGB_COLORS);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, desktop);
    if (!copied || lines != height) {
        throw std::runtime_error("the screen area could not be read");
    }

    const auto factory = pictureFactory();
    ComPtr<IWICBitmap> source;
    require(factory->CreateBitmapFromMemory(static_cast<UINT>(width), static_cast<UINT>(height),
                                            GUID_WICPixelFormat32bppBGR, static_cast<UINT>(width) * 4,
                                            static_cast<UINT>(pixels.size()), pixels.data(), &source),
            "WIC bitmap");
    savePng(*factory.Get(), *source.Get(), path);
}

// A window as Windows puts it together, also one that is cloaked and that nobody sees.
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

}  // namespace probe
