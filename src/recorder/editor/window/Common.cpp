#include "recorder/editor/window/Common.h"

#include "recorder/editor/EditorKeys.h"
#include "recorder/editor/window/Dense.h"

#include <utility>

namespace snip::recorder::editor {

void setName(const controls::ControlsWindow& window, const xaml::FrameworkElement& control, const std::wstring& name, const std::wstring& keys) {
    AutomationProperties::SetName(control, name);
    window.setTip(control, tipWords(name, keys));
}

xaml::Controls::MenuFlyout newMenu(bool isInside) {
    xaml::Controls::MenuFlyout menu;
    menu.ShouldConstrainToRootBounds(isInside);
    return menu;
}

void addChoice(const MenuItems& items, const std::wstring& words, bool isNow, std::function<void()> act) {
    const xaml::Controls::ToggleMenuFlyoutItem item;
    item.Text(words);
    item.IsChecked(isNow);
    item.Click([act = std::move(act)](const auto&, const auto&) { act(); });
    makeDense(item);
    items.Append(item);
}

}  // namespace snip::recorder::editor
