#pragma once

// The parts of Windows' controls that the editor uses, and small helpers for them.

#include "controls/Xaml.h"

#include "core/Image.h"

#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Automation.Provider.h>
#include <winrt/Windows.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <algorithm>
#include <functional>
#include <string_view>

namespace snip::recorder::editor {

namespace xaml = winrt::Windows::UI::Xaml;
using xaml::Automation::AutomationProperties;

// How a part of the window changes the model: does it, and then everything shows what is so now. If
// it fails, as with a full disk, the window says so.
using Edit = std::function<void(const std::function<void()>& change)>;
// Does something on the window's thread, a little later. Comes from any thread.
using Later = std::function<void(std::function<void()>)>;

// Something in the markup, by its name.
template <typename Type>
[[nodiscard]] Type part(const xaml::FrameworkElement& root, std::wstring_view name) {
    return root.FindName(winrt::hstring(name)).as<Type>();
}

[[nodiscard]] inline xaml::Visibility visibleIf(bool condition) noexcept {
    return condition ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
}

// Has Narrator say something that has just changed, without the focus moving there.
inline void announce(const xaml::FrameworkElement& element, std::wstring_view words) {
    using namespace xaml::Automation::Peers;
    if (const auto peer = FrameworkElementAutomationPeer::FromElement(element)) {
        peer.RaiseNotificationEvent(AutomationNotificationKind::Other, AutomationNotificationProcessing::MostRecent, words,
                                    L"SnippingEditor");
    }
}

// Pixels that are opaque, as a picture for the window. Uses the one that is there if its size is right.
inline void copyInto(xaml::Media::Imaging::WriteableBitmap& bitmap, const Image& image) {
    const auto width = static_cast<std::int32_t>(image.width());
    const auto height = static_cast<std::int32_t>(image.height());
    if (!bitmap || bitmap.PixelWidth() != width || bitmap.PixelHeight() != height) {
        bitmap = xaml::Media::Imaging::WriteableBitmap(width, height);
    }
    const auto pixels = std::as_bytes(image.pixels());
    std::copy(pixels.begin(), pixels.end(), reinterpret_cast<std::byte*>(bitmap.PixelBuffer().data()));
    bitmap.Invalidate();
}

}  // namespace snip::recorder::editor
