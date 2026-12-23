#pragma once

#include "app/Program.h"

namespace snip::recorder::editor {

// Is the editor of one recording from now on, in this process, until its window is closed and the
// app has the GIF. For app::Setup::edit, after openEditor() has started the program. Returns what
// the process ends with: anything but 0 tells the app that changes were lost.
[[nodiscard]] int runEditor(const StartOrder& order, const app::Setup& setup);

}  // namespace snip::recorder::editor
