#pragma once

#include <windows.h>

namespace snip::recorder {

// For threads that work on GIFs and small pictures: those can wait, whatever else runs on the PC
// can't.
inline void workInTheBackground() noexcept { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }

}  // namespace snip::recorder
