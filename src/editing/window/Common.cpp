#include "editing/window/Common.h"

#include "editing/Keys.h"
#include "editing/window/Dense.h"

#include <utility>

namespace snip::editing {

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

void addCommand(const MenuItems& items, const CommandLook& look, const std::wstring& keys, const Icon& icon, std::function<void()> act, bool isSwitch) {
    const auto choice = isSwitch ? xaml::Controls::ToggleMenuFlyoutItem() : nullptr;
    const xaml::Controls::MenuFlyoutItem item = isSwitch ? choice.as<xaml::Controls::MenuFlyoutItem>() : xaml::Controls::MenuFlyoutItem();
    if (isSwitch) {
        choice.IsChecked(look.isChecked);
    }
    item.Text(look.name);
    item.IsEnabled(look.isOn);
    item.KeyboardAcceleratorTextOverride(keys);
    if (icon.letter != 0 || icon.drawing) {
        item.Icon(elementOf(icon));
    }
    item.Click([act = std::move(act)](const auto&, const auto&) { act(); });
    makeDense(item);
    items.Append(item);
}

}  // namespace snip::editing
