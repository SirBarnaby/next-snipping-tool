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

// Before the program is removed: takes back all that it has told Windows, and its settings. Snips
// that still wait for their folder are saved, into the usual folder if theirs is gone. Nothing that
// was saved is touched.
void leaveNothingBehind(const Setup& setup);

}  // namespace snip::app
