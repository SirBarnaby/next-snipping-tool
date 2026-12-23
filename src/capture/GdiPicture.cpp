#include "capture/GdiPicture.h"

#include "win/Handle.h"

#include <memory>
#include <span>

namespace snip::capture {

namespace {

struct ScreenDcReleaser {
    using pointer = HDC;
    void operator()(HDC dc) const noexcept { ReleaseDC(nullptr, dc); }
};
struct DcDeleter {
    using pointer = HDC;
    void operator()(HDC dc) const noexcept { DeleteDC(dc); }
};
struct BitmapDeleter {
    using pointer = HBITMAP;
    void operator()(HBITMAP bitmap) const noexcept { DeleteObject(bitmap); }
};

}  // namespace

Image readWithGdi(const Rect& area) {
    const int width = area.width();
    const int height = area.height();
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    const std::unique_ptr<HDC, ScreenDcReleaser> desktop(GetDC(nullptr));
    // Declared before the DC that holds it, so it goes after it.
    const std::unique_ptr<HBITMAP, BitmapDeleter> bitmap(
        CreateDIBSection(desktop.get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    const std::unique_ptr<HDC, DcDeleter> memory(CreateCompatibleDC(desktop.get()));
    if (!desktop || !bitmap || !memory || !SelectObject(memory.get(), bitmap.get()) ||
        !BitBlt(memory.get(), 0, 0, width, height, desktop.get(), area.left, area.top, SRCCOPY)) {
        throwLastError("reading the desktop with GDI");
    }
    GdiFlush();
    const std::size_t stride = static_cast<std::size_t>(width) * Image::BytesPerPixel;
    return Image::fromRows(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                           {static_cast<const std::byte*>(bits), stride * static_cast<std::size_t>(height)}, stride);
}

}  // namespace snip::capture
