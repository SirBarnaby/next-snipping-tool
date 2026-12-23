#include "app/Shortcuts.h"

#include <utility>

namespace snip::app {

Shortcuts::Shortcuts(std::vector<Action> actions, const std::wstring& registry) : store_(registry) {
    for (Action& action : actions) {
        all_.push_back({.action = std::move(action), .keys = {}, .hotKey = nullptr});
    }
}

void Shortcuts::use(const Settings& settings) {
    // First all that go, since two of them may have changed places.
    for (Held& each : all_) {
        const Shortcut& wanted = settings.*each.action.keys;
        if (each.keys != wanted) {
            each.hotKey.reset();
            each.keys = wanted;
        }
    }
    for (Held& each : all_) {
        if (each.keys.isOn && !each.hotKey) {
            auto hotKey = std::make_unique<keys::HotKey>(each.keys, each.action.pressed);
            if (hotKey->isOurs()) {
                each.hotKey = std::move(hotKey);
            }
        }
        store_.noteShortcut(each.action.keys, each.hotKey || !each.keys.isOn);
    }
}

}  // namespace snip::app
