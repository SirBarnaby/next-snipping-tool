#pragma once

#include "Check.h"
#include "core/Image.h"
#include "win/Handle.h"

#include <windows.h>
#include <dwmapi.h>

#include <cstdint>
#include <cstring>

// Windows of ours as Windows puts them together, also those that never reach the screen.
namespace snip::test {

// 0xAARRGGBB
inline std::uint32_t pixelOf(const Image& image, int x, int y) {
    std::uint32_t value = 0;
    std::memcpy(&value, image.row(static_cast<std::uint32_t>(y)).data() + static_cast<std::size_t>(x) * Image::BytesPerPixel, sizeof value);
    return value;
}

// Over black where nothing is.
[[nodiscard]] inline Image printed(HWND window) {
    DwmFlush();
    DwmFlush();
    RECT place{};
    GetWindowRect(window, &place);
    const int width = place.right - place.left;
    const int height = place.bottom - place.top;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(nullptr));
    const Owned<HBITMAP, DeleteObject> bitmap(CreateDIBSection(memory.get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    HGDIOBJ const before = SelectObject(memory.get(), bitmap.get());
    CHECK(PrintWindow(window, memory.get(), PW_RENDERFULLCONTENT));
    GdiFlush();
    Image image(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    std::memcpy(image.pixels().data(), bits, image.pixels().size());
    SelectObject(memory.get(), before);
    return image;
}

}  // namespace snip::test
