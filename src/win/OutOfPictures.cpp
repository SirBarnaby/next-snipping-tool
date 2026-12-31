#include "win/OutOfPictures.h"

#include "win/Handle.h"

#include <stdexcept>

namespace snip {

void keepOutOfPictures(HWND window) {
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) == 0) {
        throw std::invalid_argument("only a layered window stays out of pictures");
    }
    markOutOfPictures(window);
}

// Windows can be short of memory for a moment and refuse then, though the same call works right after.
void markOutOfPictures(HWND window) {
    constexpr int Most = 10;
    constexpr DWORD BetweenMs = 20;
    for (int i = 1; !SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE); ++i) {
        if (i == Most || !IsWindow(window)) {
            throwLastError("SetWindowDisplayAffinity");
        }
        Sleep(BetweenMs);
    }
}

bool isOutOfPictures(HWND window) noexcept {
    DWORD affinity = WDA_NONE;
    return GetWindowDisplayAffinity(window, &affinity) && affinity == WDA_EXCLUDEFROMCAPTURE;
}

}  // namespace snip
