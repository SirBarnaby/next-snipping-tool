#pragma once

#include "core/Settings.h"
#include "keys/HotKey.h"
#include "settings/SettingsStore.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace snip::app {

// The shortcuts that Windows gives to the app. All but the one for a snip, which needs KeyListener.
class Shortcuts {
public:
    struct Action {
        Shortcut Settings::* keys;
        std::function<void()> pressed;
    };
    Shortcuts(std::vector<Action> actions, const std::wstring& registry);

    // Takes the keys that are set now and gives all others back. One that another app has is tried
    // again each time, and the settings window hears of it.
    void use(const Settings& settings);
    // Gives all of them back, for another process of ours.
    void letGo() noexcept { all_.clear(); }

private:
    struct Held {
        Action action;
        Shortcut keys;
        std::unique_ptr<keys::HotKey> hotKey;  // only while Windows gives it to us
    };
    std::vector<Held> all_;
    SettingsStore store_;
};

}  // namespace snip::app
