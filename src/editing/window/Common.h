#pragma once

#include "controls/ControlsWindow.h"
#include "editing/Tools.h"
#include "editing/window/Icons.h"
#include "editing/window/Xaml.h"

#include <functional>
#include <string>

// What several parts of a window do, always in the same way.
namespace snip::editing {

// What Narrator calls a control. With its shortcut it also shows when the pointer rests there.
void setName(const controls::ControlsWindow& window, const xaml::FrameworkElement& control, const std::wstring& name, const std::wstring& keys = {});

// `isInside` keeps it in the window. Otherwise it has one of its own, and can be larger than ours.
[[nodiscard]] xaml::Controls::MenuFlyout newMenu(bool isInside);

using MenuItems = winrt::Windows::Foundation::Collections::IVector<xaml::Controls::MenuFlyoutItemBase>;
// One of several, of which only one can be so.
void addChoice(const MenuItems& items, const std::wstring& words, bool isNow, std::function<void()> act);
// One that does something. With `isSwitch` it shows whether that is on.
void addCommand(const MenuItems& items, const CommandLook& look, const std::wstring& keys, const Icon& icon, std::function<void()> act, bool isSwitch = false);

}  // namespace snip::editing
