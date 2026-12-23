#pragma once

#include "app/App.h"
#include "core/StartOrder.h"
#include "win/Handle.h"

#include <functional>
#include <string>
#include <vector>

namespace snip::app {

// Where the program keeps its things and how it starts itself. A test has places of its own, so
// it never meets an app that is in use.
struct Setup {
    App::Places places;
    std::wstring signIn;   // see SignIn
    std::wstring classes;  // see ExplorerMenu
    std::function<Handle(const std::wstring& words)> startSelf;
    // What stands before all other words when it is started like this. The recorder starts its
    // editor by itself, because it hands over more than words.
    std::vector<std::wstring> firstWords = {};
    // Is the GIF editor, until that is closed. It comes with the recorder, which this part of the
    // program doesn't know.
    std::function<int(const StartOrder& order, const Setup& setup)> edit;
};
[[nodiscard]] Setup usualSetup();

// Does what the program was started for, until that is over. Returns what the process ends with.
[[nodiscard]] int run(const StartOrder& order, const Setup& setup);

}  // namespace snip::app
