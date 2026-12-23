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

void markOutOfPictures(HWND window) {
    if (!SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE)) {
        throwLastError("SetWindowDisplayAffinity");
    }
}

bool isOutOfPictures(HWND window) noexcept {
    DWORD affinity = WDA_NONE;
    return GetWindowDisplayAffinity(window, &affinity) && affinity == WDA_EXCLUDEFROMCAPTURE;
}

}  // namespace snip
