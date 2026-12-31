#include "recorder/editor/window/Dense.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace snip::recorder::editor {
namespace {

using winrt::Windows::Foundation::IInspectable;

// Something that a control has made for itself, by the name it has in Windows' own markup. Another version of
// Windows can have none, and then the control stays as it is.
xaml::FrameworkElement findNamed(const xaml::DependencyObject& element, std::wstring_view name) {
    using xaml::Media::VisualTreeHelper;
    for (int i = 0; i < VisualTreeHelper::GetChildrenCount(element); ++i) {
        const xaml::DependencyObject child = VisualTreeHelper::GetChild(element, i);
        const auto found = child.try_as<xaml::FrameworkElement>();
        if (found && found.Name() == name) {
            return found;
        }
        if (const auto inside = findNamed(child, name)) {
            return inside;
        }
    }
    return nullptr;
}

template <typename Adjust>
void onceLaidOut(const xaml::FrameworkElement& control, Adjust adjust) {
    control.SizeChanged([adjust](const IInspectable& sender, const auto&) { adjust(sender.as<xaml::FrameworkElement>()); });
}

}  // namespace

void makeDense(const xaml::Controls::Slider& slider) {
    onceLaidOut(slider, [](const xaml::FrameworkElement& laidOut) {
        if (const auto thumb = findNamed(laidOut, L"HorizontalThumb")) {
            thumb.Height(16);
        }
    });
}

void makeDense(const xaml::Controls::ComboBox& list) {
    onceLaidOut(list, [](const xaml::FrameworkElement& laidOut) {
        if (const auto arrow = findNamed(laidOut, L"DropDownGlyph").try_as<xaml::Controls::FontIcon>()) {
            arrow.MinHeight(0);
            arrow.Margin({0, 0, 6, 0});
            arrow.FontSize(10);
        }
    });
}

void makeDense(const xaml::Controls::CheckBox& box) {
    onceLaidOut(box, [](const xaml::FrameworkElement& laidOut) {
        constexpr double Side = 16;
        if (const auto square = findNamed(laidOut, L"NormalRectangle")) {
            square.Width(Side);
            square.Height(Side);
        }
        if (const auto check = findNamed(laidOut, L"CheckGlyph").try_as<xaml::Controls::FontIcon>()) {
            check.FontSize(Side);
        }
    });
}

void makeDense(const xaml::Controls::MenuFlyoutItemBase& item) {
    item.FontSize(12);
    item.MinHeight(0);
    item.Padding({11, 4, 11, 5});
}

void fitWords(const xaml::Controls::CheckBox& box, int textPercent) {
    constexpr double WordSize = 12;
    constexpr double LineOfFont = 1.33;
    constexpr double Height = 32;  // that Windows gives the square, which is in the middle of it
    constexpr double Spare = 4;    // of it above and below, where the rows beside it can be
    const double line = std::ceil(controls::enlarged(WordSize, textPercent) * LineOfFont);
    const double above = std::max(0.0, (Height - line) / 2);
    box.Content().as<xaml::FrameworkElement>().Margin({0, above, 0, above});
    const double around = std::max(-above, -Spare);
    box.Margin({0, around, 0, around});
}

}  // namespace snip::recorder::editor
