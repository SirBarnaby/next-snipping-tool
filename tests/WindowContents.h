#pragma once

#include "Check.h"
#include "controls/Xaml.h"

#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Automation.Provider.h>

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>
#include <vector>

// What is in a window with Windows' controls, and how a person would use it.
namespace snip::test {

namespace xaml = snip::controls::xaml;

// Null, and said, if the menu has no such line.
inline xaml::Controls::MenuFlyoutItem itemOf(const xaml::Controls::MenuFlyout& menu, const wchar_t* words) {
    for (const auto& each : menu.Items()) {
        if (const auto item = each.try_as<xaml::Controls::MenuFlyoutItem>(); item && item.Text() == words) {
            return item;
        }
    }
    std::fprintf(stderr, "the menu has no %ls\n", words);
    return nullptr;
}

inline void press(const xaml::UIElement& button) {
    using namespace xaml::Automation;
    Peers::FrameworkElementAutomationPeer::CreatePeerForElement(button).as<Provider::IInvokeProvider>().Invoke();
}

inline void toggle(const xaml::UIElement& button) {
    using namespace xaml::Automation;
    Peers::FrameworkElementAutomationPeer::CreatePeerForElement(button).as<Provider::IToggleProvider>().Toggle();
}

// In the units of the controls.
inline void resize(HWND window, int width, int height) {
    const auto dpi = static_cast<int>(GetDpiForWindow(window));
    SetWindowPos(window, nullptr, 0, 0, MulDiv(width, dpi, 96), MulDiv(height, dpi, 96), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// The words in the window that aren't there as a whole.
inline std::vector<std::wstring> cutOffIn(const xaml::FrameworkElement& window) {
    using xaml::Media::VisualTreeHelper;
    constexpr double Rounding = 1;
    std::vector<std::wstring> found;
    const std::function<void(const xaml::DependencyObject&)> look = [&](const xaml::DependencyObject& part) {
        const auto element = part.try_as<xaml::UIElement>();
        if (element && (element.Visibility() == xaml::Visibility::Collapsed || element.Opacity() == 0)) {
            return;
        }
        if (part.try_as<xaml::Controls::ListView>()) {
            return;  // it goes on beside the window
        }
        const auto words = part.try_as<xaml::Controls::TextBlock>();
        const auto isIcon = [](wchar_t letter) { return letter >= 0xE000 && letter < 0xF900; };
        if (words && !words.Text().empty() && !isIcon(words.Text()[0]) && words.ActualWidth() > 0) {
            xaml::Controls::TextBlock whole;
            whole.Text(words.Text());
            whole.FontSize(words.FontSize());
            whole.FontFamily(words.FontFamily());
            whole.TextWrapping(words.TextWrapping());
            const bool wraps = words.TextWrapping() != xaml::TextWrapping::NoWrap;
            constexpr float Unlimited = std::numeric_limits<float>::infinity();
            whole.Measure({wraps ? static_cast<float>(std::ceil(words.ActualWidth())) : Unlimited, Unlimited});
            const auto size = whole.DesiredSize();
            bool isWhole = true;
            bool isInScroller = false;
            for (auto around = VisualTreeHelper::GetParent(part).try_as<xaml::FrameworkElement>(); around;
                 around = VisualTreeHelper::GetParent(around).try_as<xaml::FrameworkElement>()) {
                if (around.try_as<xaml::Controls::Canvas>()) {
                    break;
                }
                const auto at = words.TransformToVisual(around).TransformBounds({0, 0, size.Width, size.Height});
                const bool fitsAcross = at.X >= -Rounding && at.X + at.Width <= around.ActualWidth() + Rounding;
                const bool fitsDown = at.Y >= -Rounding && at.Y + at.Height <= around.ActualHeight() + Rounding;
                if (const auto scroller = around.try_as<xaml::Controls::ScrollViewer>()) {
                    using xaml::Controls::ScrollBarVisibility;  // what is further off can be scrolled to, if a bar says so
                    isWhole = isWhole && (fitsAcross || scroller.HorizontalScrollBarVisibility() == ScrollBarVisibility::Auto) &&
                              (fitsDown || scroller.VerticalScrollBarVisibility() == ScrollBarVisibility::Auto);
                    break;
                }
                isInScroller = isInScroller || around.try_as<xaml::Controls::ScrollContentPresenter>();
                isWhole = isWhole && (isInScroller || (fitsAcross && fitsDown));
                if (around == window) {
                    break;
                }
            }
            if (!isWhole) {
                found.push_back(std::wstring(words.Text()));
            }
        }
        for (int i = 0; i < VisualTreeHelper::GetChildrenCount(part); ++i) {
            look(VisualTreeHelper::GetChild(part, i));
        }
    };
    look(window);
    return found;
}

}  // namespace snip::test
