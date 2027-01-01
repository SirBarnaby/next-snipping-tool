#include "draw/Menus.h"

#include "draw/DrawWindow.h"
#include "draw/ProMarkup.h"
#include "editing/window/Common.h"

namespace snip::draw {

controls::xaml::Controls::MenuFlyout menuOf(DrawWindow& window, std::initializer_list<Group> groups, const std::function<void(Command)>& run) {
    const auto menu = editing::newMenu(window.window().isUnseen());
    for (const Group& group : groups) {
        bool isNew = menu.Items().Size() > 0;
        for (const Command command : group) {
            if (!window.isOn(command)) {
                continue;
            }
            if (isNew) {
                menu.Items().Append(controls::xaml::Controls::MenuFlyoutSeparator());
                isNew = false;
            }
            editing::CommandLook look = window.model().look(command);
            look.isOn = true;
            editing::addCommand(menu.Items(), look, keyWords(command), iconOf(command), [run, command] { run(command); });
        }
    }
    return menu;
}

controls::xaml::Controls::MenuFlyout snipMenu(DrawWindow& window, const Group& look, const std::function<void(Command)>& run) {
    using enum Command;
    return menuOf(window, {{Copy, Pin}, {Save, SaveAs}, {Share, Print, OpenWith}, look, {Settings}}, run);
}

}  // namespace snip::draw
