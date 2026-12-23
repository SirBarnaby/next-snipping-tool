#pragma once

#include "core/Choosing.h"

#include <windows.h>

#include <functional>
#include <vector>

namespace snip {

// The windows that can be snipped now, from the front to the back, each as large as people see
// it: without the clear edge that Windows adds for grabbing it. `isOurs` leaves out windows of
// our own that show at the moment.
[[nodiscard]] std::vector<SnipWindow> findSnipWindows(const std::function<bool(HWND)>& isOurs);

}  // namespace snip
