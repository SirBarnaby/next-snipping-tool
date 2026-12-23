#pragma once

#include "controls/ControlsWindow.h"

#include "Picture.h"

#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

// A picture of a window with Windows' own controls, which never has to reach the screen for it.
namespace probe {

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

inline void saveControls(snip::controls::ControlsWindow& window, const wchar_t* path) {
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

}  // namespace probe
