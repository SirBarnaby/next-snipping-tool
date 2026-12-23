#pragma once

#include "controls/ControlsWindow.h"

#include "Picture.h"

#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include <string>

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

// `scale` says how many pixels it draws where the screen has one, as at a larger scaling. False if
// the element doesn't draw itself, as those with a shadow don't.
[[nodiscard]] inline bool saveElement(snip::controls::ControlsWindow& window, const winrt::Windows::UI::Xaml::UIElement& element,
                        const std::wstring& path, double scale = 1) {
    winrt::Windows::UI::Xaml::Media::Imaging::RenderTargetBitmap bitmap;
    const auto size = element.RenderSize();
    const auto drawing = bitmap.RenderAsync(element, static_cast<int>(size.Width * scale), static_cast<int>(size.Height * scale));
    waitFor(window, drawing);
    drawing.GetResults();
    const auto reading = bitmap.GetPixelsAsync();
    waitFor(window, reading);
    const auto pixels = reading.GetResults();
    const auto width = static_cast<UINT>(bitmap.PixelWidth());
    const auto height = static_cast<UINT>(bitmap.PixelHeight());
    if (width == 0 || height == 0) {
        return false;
    }
    const auto factory = pictureFactory();
    ComPtr<IWICBitmap> picture;
    require(factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppPBGRA, width * 4, pixels.Length(),
                                            pixels.data(), &picture),
            "WIC bitmap");
    savePng(*factory.Get(), *picture.Get(), path.c_str());
    return true;
}

inline void saveControls(snip::controls::ControlsWindow& window, const std::wstring& path, double scale = 1) {
    if (!saveElement(window, window.root(), path, scale)) {
        throw std::runtime_error("the window doesn't draw itself");
    }
}

// Lists, menus and questions lie in layers of their own over the window. The first one that is open.
[[nodiscard]] inline bool saveLayer(snip::controls::ControlsWindow& window, const std::wstring& path, double scale = 1) {
    using namespace winrt::Windows::UI::Xaml;
    for (const auto& popup : Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(window.root().XamlRoot())) {
        const UIElement layer = popup.Child();
        if (!layer || layer.RenderSize().Width == 0) {
            continue;
        }
        return saveElement(window, layer, path, scale) ||
               saveElement(window, Media::VisualTreeHelper::GetChild(layer, 0).as<UIElement>(), path, scale);
    }
    return false;
}

}  // namespace probe
