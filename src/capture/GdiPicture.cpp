#include "capture/GdiPicture.h"

#include "win/Handle.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

namespace snip::capture {

namespace {

struct ScreenDcReleaser {
    using pointer = HDC;
    void operator()(HDC dc) const noexcept { ReleaseDC(nullptr, dc); }
};

// The pointer over one plain color, as Windows draws it.
std::vector<std::uint32_t> drawnOver(HDC desktop, HCURSOR pointer, int side, COLORREF color) {
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), side, -side, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    const Owned<HBITMAP, DeleteObject> bitmap(CreateDIBSection(desktop, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(desktop));
    const Owned<HBRUSH, DeleteObject> brush(CreateSolidBrush(color));
    if (!bitmap || !memory || !SelectObject(memory.get(), bitmap.get())) {
        return {};
    }
    const RECT whole{0, 0, side, side};
    FillRect(memory.get(), &whole, brush.get());
    DrawIconEx(memory.get(), 0, 0, pointer, 0, 0, 0, nullptr, DI_NORMAL);
    GdiFlush();
    const auto* const pixels = static_cast<const std::uint32_t*>(bits);
    return {pixels, pixels + static_cast<std::size_t>(side) * static_cast<std::size_t>(side)};
}

}  // namespace

Pointer pointerWithGdi(const Rect& screen) {
    CURSORINFO now{};
    now.cbSize = sizeof now;
    if (!GetCursorInfo(&now) || (now.flags & CURSOR_SHOWING) == 0 || !screen.contains({now.ptScreenPos.x, now.ptScreenPos.y})) {
        return {};
    }
    ICONINFO about{};
    if (!GetIconInfo(now.hCursor, &about)) {
        return {};
    }
    const Owned<HBITMAP, DeleteObject> mask(about.hbmMask);
    const Owned<HBITMAP, DeleteObject> colors(about.hbmColor);
    BITMAP size{};
    GetObjectW(mask.get(), sizeof size, &size);
    const Point corner{now.ptScreenPos.x - static_cast<int>(about.xHotspot) - screen.left,
                       now.ptScreenPos.y - static_cast<int>(about.yHotspot) - screen.top};
    auto shape = std::make_shared<PointerShape>();
    shape->hotspot = {static_cast<int>(about.xHotspot), static_cast<int>(about.yHotspot)};
    if (!colors) {
        // Such as the one over text, which turns the colors around that it lies on.
        shape->kind = PointerShape::Kind::Monochrome;
        shape->width = static_cast<std::uint32_t>(size.bmWidth);
        shape->height = static_cast<std::uint32_t>(size.bmHeight / 2);
        shape->stride = static_cast<std::size_t>(size.bmWidthBytes);
        shape->bytes.resize(shape->stride * static_cast<std::size_t>(size.bmHeight));
        if (GetBitmapBits(mask.get(), static_cast<LONG>(shape->bytes.size()), shape->bytes.data()) != static_cast<LONG>(shape->bytes.size())) {
            return {};
        }
        return {.shape = std::move(shape), .corner = corner, .visible = true};
    }
    const int side = std::max<int>(size.bmWidth, size.bmHeight);
    const std::unique_ptr<HDC, ScreenDcReleaser> desktop(GetDC(nullptr));
    const auto black = drawnOver(desktop.get(), now.hCursor, side, RGB(0, 0, 0));
    const auto white = drawnOver(desktop.get(), now.hCursor, side, RGB(255, 255, 255));
    if (black.empty() || white.empty()) {
        return {};
    }
    // What differs between the two shines through.
    shape->width = shape->height = static_cast<std::uint32_t>(side);
    shape->stride = static_cast<std::size_t>(side) * 4;
    shape->bytes.resize(shape->stride * static_cast<std::size_t>(side));
    for (std::size_t i = 0; i < black.size(); ++i) {
        const int through = static_cast<int>(white[i] >> 8 & 0xFF) - static_cast<int>(black[i] >> 8 & 0xFF);
        const std::uint32_t alpha = static_cast<std::uint32_t>(std::clamp(255 - through, 0, 255));
        std::uint32_t pixel = alpha << 24;
        for (int shift = 0; shift < 24 && alpha > 0; shift += 8) {
            pixel |= std::min(255u, (black[i] >> shift & 0xFF) * 255 / alpha) << shift;
        }
        std::memcpy(shape->bytes.data() + i * 4, &pixel, sizeof pixel);
    }
    return {.shape = std::move(shape), .corner = corner, .visible = true};
}

Image readWithGdi(const Rect& area) {
    const int width = area.width();
    const int height = area.height();
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    const std::unique_ptr<HDC, ScreenDcReleaser> desktop(GetDC(nullptr));
    // Declared before the DC that holds it, so it goes after it.
    const Owned<HBITMAP, DeleteObject> bitmap(
        CreateDIBSection(desktop.get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(desktop.get()));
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
