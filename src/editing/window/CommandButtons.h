#pragma once

#include "controls/ControlsWindow.h"
#include "editing/Tools.h"
#include "editing/window/Common.h"
#include "editing/window/Xaml.h"

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace snip::editing {

// A command that has a button or a switch, by the name that it has in the markup.
template <typename Command>
struct CommandPart {
    Command command{};
    const wchar_t* name = nullptr;
};

// The buttons of a window for all that it can do. What words they have is in the markup.
template <typename Command>
class CommandButtons {
public:
    // `keysOf` says what a command's shortcut is called.
    CommandButtons(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, std::span<const CommandPart<Command>> parts,
                   std::wstring (*keysOf)(Command), const std::function<void(Command)>& run)
        : window_(window), keysOf_(keysOf) {
        for (const auto& [command, name] : parts) {
            const auto control = part<xaml::Controls::Primitives::ButtonBase>(content, name);
            const auto words = content.FindName(std::wstring(name) + L"Words").template try_as<xaml::Controls::TextBlock>();
            AutomationProperties::SetAcceleratorKey(control, keysOf_(command));
            control.Click([run, which = command](const auto&, const auto&) { run(which); });
            buttons_.push_back({.command = command, .control = control, .words = words});
        }
    }
    CommandButtons(const CommandButtons&) = delete;
    CommandButtons& operator=(const CommandButtons&) = delete;

    // As they look now.
    void show(const std::function<CommandLook(Command)>& lookOf) const {
        for (const Button& button : buttons_) {
            const CommandLook look = lookOf(button.command);
            const auto& control = button.control;
            control.IsEnabled(look.isOn);
            if (const auto toggle = control.template try_as<xaml::Controls::Primitives::ToggleButton>()) {
                toggle.IsChecked(look.isChecked);
            }
            if (button.words) {
                button.words.Text(look.words);
            }
            if (AutomationProperties::GetName(control) != look.name) {
                setName(window_, control, look.name, keysOf_(button.command));
            }
        }
    }

private:
    struct Button {
        Command command{};
        xaml::Controls::Primitives::ButtonBase control;
        xaml::Controls::TextBlock words;  // null if it has none
    };

    const controls::ControlsWindow& window_;
    std::wstring (*keysOf_)(Command);
    std::vector<Button> buttons_;
};

}  // namespace snip::editing
