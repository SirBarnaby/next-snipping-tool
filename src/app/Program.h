#pragma once

#include "app/App.h"
#include "core/StartOrder.h"
#include "win/Handle.h"

#include <functional>
#include <string>

namespace snip::app {

// Where the program keeps its things and how it starts itself. A test has places of its own, so
// it never meets an app that is in use.
struct Setup {
    App::Places places;
    std::wstring signIn;   // see SignIn
    std::wstring classes;  // see ExplorerMenu
    std::function<Handle(const std::wstring& words)> startSelf;
};
[[nodiscard]] Setup usualSetup();

// Does what the program was started for, until that is over. Returns what the process ends with.
[[nodiscard]] int run(const StartOrder& order, const Setup& setup);

}  // namespace snip::app
