#pragma once

#include "app/App.h"
#include "app/SnipSide.h"
#include "clipboard/Board.h"
#include "core/StartOrder.h"
#include "recorder/Recordings.h"
#include "win/Handle.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace snip::app {

// For a test of the whole app: screens that don't exist, and what it needs to play the person.
struct Stage {
    struct Parts {
        App& app;
        SnipSide& snips;
        recorder::Recordings& recordings;
        clipboard::Board& board;
        std::function<void()> pressGifKeys;  // what the shortcut for a GIF does
    };
    view::SnipView::FindSights findSights;
    std::function<recorder::ScreenSource()> source;
    // On the app's thread, on which all of the parts have to be used. They go when the app ends.
    std::function<void(const Parts& parts)> ready;
};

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
    std::shared_ptr<const Stage> stage = {};  // null but in a test
};
[[nodiscard]] Setup usualSetup();

// Does what the program was started for, until that is over. Returns what the process ends with.
[[nodiscard]] int run(const StartOrder& order, const Setup& setup);

}  // namespace snip::app
