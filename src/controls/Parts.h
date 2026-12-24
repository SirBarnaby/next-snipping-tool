#pragma once

#include "controls/Xaml.h"
#include "core/Image.h"

#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <atomic>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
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

// On a canvas, in its units.
inline void place(const xaml::FrameworkElement& element, double left, double top, double width, double height) {
    xaml::Controls::Canvas::SetLeft(element, left);
    xaml::Controls::Canvas::SetTop(element, top);
    element.Width(width);
    element.Height(height);
}

// 0xRRGGBB
[[nodiscard]] inline winrt::Windows::UI::Color toColor(std::uint32_t color) noexcept {
    return {255, static_cast<std::uint8_t>(color >> 16), static_cast<std::uint8_t>(color >> 8), static_cast<std::uint8_t>(color)};
}

[[nodiscard]] inline bool isDown(winrt::Windows::System::VirtualKey key) noexcept {
    return GetKeyState(static_cast<int>(key)) < 0;
}

// An experiment: which way of setting the pointer counts.
inline std::atomic<int> pointerTry = 0;
inline std::atomic<HCURSOR> pointerWanted = nullptr;
inline void pointerLog(const std::string& words) {
    static std::mutex oneAtATime;
    static std::set<std::string> said;
    const std::scoped_lock lock(oneAtATime);
    const std::string line = "try " + std::to_string(pointerTry) + ": " + words;
    if (said.insert(line).second) {
        std::ofstream("C:\\pointer-log.txt", std::ios::app) << line << "\n";
    }
}
inline std::map<HWND, WNDPROC> watched;
inline std::string kindOf(HWND window) {
    char kind[128]{};
    GetClassNameA(window, kind, 128);
    return kind;
}
inline LRESULT CALLBACK hearPointer(HWND window, UINT message, WPARAM wide, LPARAM data) {
    if (message == WM_SETCURSOR) {
        pointerLog(kindOf(window) + " hears WM_SETCURSOR, hit " + std::to_string(LOWORD(data)) + ", for " + kindOf(reinterpret_cast<HWND>(wide)));
        if (LOWORD(data) == HTCLIENT && pointerTry == 4 && pointerWanted.load()) {
            SetCursor(pointerWanted);
            return TRUE;
        }
    }
    return CallWindowProcW(watched[window], window, message, wide, data);
}
inline void watchChildren(HWND top) {
    EnumChildWindows(
        top,
        [](HWND child, LPARAM) -> BOOL {
            if (!watched.contains(child)) {
                const DWORD thread = GetWindowThreadProcessId(child, nullptr);
                pointerLog("child " + kindOf(child) + (thread == GetCurrentThreadId() ? ", on this thread" : ", on another thread") +
                           ", its pointer " + std::to_string(GetClassLongPtrW(child, GCLP_HCURSOR)));
                if (thread == GetCurrentThreadId()) {
                    watched[child] = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(child, GWLP_WNDPROC));
                    SetWindowLongPtrW(child, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hearPointer));
                }
            }
            return TRUE;
        },
        0);
}

// The mouse pointer over our controls.
inline void showCursor(winrt::Windows::UI::Core::CoreCursorType type) {
    using namespace winrt::Windows::UI::Core;
    if (const CoreWindow window = CoreWindow::GetForCurrentThread()) {
        window.PointerCursor(CoreCursor(type, 0));
    }
    const wchar_t* const name = type == CoreCursorType::Cross ? IDC_CROSS : type == CoreCursorType::IBeam ? IDC_IBEAM : IDC_ARROW;
    pointerWanted = LoadCursorW(nullptr, name);
    if (pointerTry == 2) {
        SetCursor(pointerWanted);
    }
    pointerLog("showCursor " + std::to_string(static_cast<int>(type)));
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
