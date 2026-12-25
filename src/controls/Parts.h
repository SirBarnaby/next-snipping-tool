#pragma once

#include "controls/Xaml.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "win/CrossPointer.h"
#include "win/Dpi.h"

#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

// Small helpers for windows that are made of Windows' own controls.
namespace snip::controls {

// Something in the markup, by its name.
template <typename Type>
[[nodiscard]] Type part(const xaml::FrameworkElement& root, std::wstring_view name) {
    return root.FindName(winrt::hstring(name)).as<Type>();
}

// Something that a control has made for itself, by its type. Nothing if there is none yet.
template <typename Type>
[[nodiscard]] Type findInside(const xaml::DependencyObject& element) {
    using xaml::Media::VisualTreeHelper;
    if (const auto found = element.try_as<Type>()) {
        return found;
    }
    for (int i = 0; i < VisualTreeHelper::GetChildrenCount(element); ++i) {
        if (const auto found = findInside<Type>(VisualTreeHelper::GetChild(element, i))) {
            return found;
        }
    }
    return nullptr;
}

[[nodiscard]] inline xaml::Visibility visibleIf(bool condition) noexcept {
    return condition ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
}

// How large text of this size is in Windows' controls when the person has chosen another text size, from 100 to
// 225 percent. Small text grows more than large text.
[[nodiscard]] inline double enlarged(double size, int textPercent) noexcept {
    return size + std::max(18 - std::exp(1.0) * std::log(size), 0.0) * (textPercent - 100) / 100;
}

// On a canvas, in its units.
inline void place(const xaml::FrameworkElement& element, double left, double top, double width, double height) {
    xaml::Controls::Canvas::SetLeft(element, left);
    xaml::Controls::Canvas::SetTop(element, top);
    element.Width(width);
    element.Height(height);
}

// Where a pointer is, in whole units of the element
[[nodiscard]] inline Point toPoint(const winrt::Windows::Foundation::Point& at) noexcept {
    return {static_cast<int>(std::lround(at.X)), static_cast<int>(std::lround(at.Y))};
}

// 0xRRGGBB
[[nodiscard]] inline winrt::Windows::UI::Color toColor(std::uint32_t color) noexcept {
    return {255, static_cast<std::uint8_t>(color >> 16), static_cast<std::uint8_t>(color >> 8), static_cast<std::uint8_t>(color)};
}

[[nodiscard]] inline bool isDown(winrt::Windows::System::VirtualKey key) noexcept {
    return GetKeyState(static_cast<int>(key)) < 0;
}

// The mouse pointer over our controls.
inline void showCursor(winrt::Windows::UI::Core::CoreCursorType type) {
    using namespace winrt::Windows::UI::Core;
    if (const CoreWindow window = CoreWindow::GetForCurrentThread()) {
        window.PointerCursor(CoreCursor(type, 0));
    }
}

// The cross for choosing an area, in the color of the line that it draws. Windows' controls only know
// Windows' own pointers, so this is needed with each move over the place it is for. showCursor() ends it.
inline void showCross(look::Color line) {
    static thread_local CrossPointer cross;
    POINT at{};
    GetCursorPos(&at);
    SetCursor(cross.get(line, dpiOf(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST))));
}

// A bar whose words stand beside its icons. Windows makes it as high as words of the usual size need, and
// cuts larger ones off. Also for later, when the size has changed.
inline void fitToWords(const xaml::Controls::CommandBar& bar, int textPercent) {
    constexpr double Usual = 40;
    constexpr double Words = 16;   // a line at the usual size
    constexpr double Around = 24;  // above and below them
    const double height = std::max(Usual, std::ceil(Words * textPercent / 100 + Around));
    const auto set = [&](const wchar_t* what, const auto& value) { bar.Resources().Insert(winrt::box_value(what), winrt::box_value(value)); };
    set(L"AppBarThemeCompactHeight", height);
    // What has no words stays in line with the rest: icons alone, "..." and the lines between the buttons.
    const double down = (height - Usual) / 2;
    set(L"AppBarButtonContentViewboxCompactMargin", xaml::Thickness{0, 12 + down, 0, 12 + down});
    set(L"CommandBarMoreButtonMargin", xaml::Thickness{14, 19 + down, 14, 0});
    for (const auto& command : bar.PrimaryCommands()) {
        if (const auto line = command.try_as<xaml::Controls::AppBarSeparator>()) {
            line.Margin({0, down, 0, 0});
        }
    }
    // It only looks there while it is put together.
    if (const auto how = bar.Template()) {
        bar.Template(nullptr);
        bar.Template(how);
    }
}

// Has Narrator say something that has just changed, without the focus moving there. Only elements
// that Narrator knows can speak, so not a panel without a name.
inline void announce(const xaml::FrameworkElement& element, std::wstring_view words) {
    using namespace xaml::Automation::Peers;
    if (const auto peer = FrameworkElementAutomationPeer::FromElement(element); peer && !words.empty()) {
        peer.RaiseNotificationEvent(AutomationNotificationKind::Other, AutomationNotificationProcessing::MostRecent, words,
                                    L"Snipping");
    }
}

// An opaque picture for an Image. Uses the bitmap that is there if its size is right.
inline void copyInto(xaml::Media::Imaging::WriteableBitmap& bitmap, const Image& image) {
    const auto width = static_cast<std::int32_t>(image.width());
    const auto height = static_cast<std::int32_t>(image.height());
    if (!bitmap || bitmap.PixelWidth() != width || bitmap.PixelHeight() != height) {
        bitmap = xaml::Media::Imaging::WriteableBitmap(width, height);
    }
    std::ranges::copy(image.pixels(), reinterpret_cast<std::byte*>(bitmap.PixelBuffer().data()));
    bitmap.Invalidate();
}

}  // namespace snip::controls
