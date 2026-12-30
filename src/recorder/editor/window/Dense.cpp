#include "recorder/editor/window/Dense.h"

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

}  // namespace snip::recorder::editor
