#pragma once

#include "win/Handle.h"

namespace snip {

// A bitmap that both GDI and we can draw into, with 32 bits for each pixel and the top row first.
struct Bitmap {
    Bitmap(int width, int height) noexcept {
        BITMAPINFO about{};
        about.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        handle.reset(CreateDIBSection(nullptr, &about, DIB_RGB_COLORS, &pixels, nullptr, 0));
    }

    void* pixels = nullptr;
    Owned<HBITMAP, DeleteObject> handle;  // null if there is no memory for it
};

}  // namespace snip
