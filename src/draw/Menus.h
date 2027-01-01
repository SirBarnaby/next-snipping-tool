#pragma once

#include "controls/Xaml.h"
#include "draw/DrawCommands.h"

#include <functional>
#include <initializer_list>
#include <vector>

namespace snip::draw {

class DrawWindow;

// Commands that belong together.
using Group = std::vector<Command>;
// A menu with those of them that can be done now, and a line between two groups.
[[nodiscard]] controls::xaml::Controls::MenuFlyout menuOf(DrawWindow& window, std::initializer_list<Group> groups, const std::function<void(Command)>& run);

// That of the right button on the snip itself. The order is that of the one menu of a snip, see core/SnipMenu.h, with what
// only one mode has in `look`.
[[nodiscard]] controls::xaml::Controls::MenuFlyout snipMenu(DrawWindow& window, const Group& look, const std::function<void(Command)>& run);

}  // namespace snip::draw
