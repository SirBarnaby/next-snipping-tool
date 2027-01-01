#pragma once

#include "app/Program.h"

#include <windows.h>

#include <chrono>
#include <functional>

namespace snip::app {

// What setup needs from the program itself.

// Asks our other processes to end, as Windows does when it shuts down, and waits for them. The
// windows come first, because a drawing is saved by the app. False if one stays, as when somebody
// has to be asked about a drawing and doesn't answer in time.
[[nodiscard]] bool endRunning(const std::function<bool(DWORD process)>& isOurs, std::chrono::milliseconds longest);

// The next two before the program is removed. Nothing that was saved is touched.
//
// Saves the snips that still wait for their folder and the GIFs that were still being finished, into
// the usual folder if theirs is gone. Can be done any number of times.
void saveTheRest(const Setup& setup);
struct LeftBehind {
    std::wstring folder;     // empty if nothing is
    bool isUnsaved = false;  // snips and GIFs that couldn't be saved. Otherwise pictures that the person has put there
};
// Takes back all that the program has told Windows, and its settings and own files. Does nothing as
// long as somebody still works on a drawing.
[[nodiscard]] LeftBehind leaveNothingBehind(const Setup& setup, const std::function<bool(DWORD process)>& isOurs);

}  // namespace snip::app
