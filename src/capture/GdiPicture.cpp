#include "capture/GdiPicture.h"

#include "capture/ScreenTaken.h"
#include "win/Bitmap.h"
#include "win/Handle.h"
#include "win/PcLock.h"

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
    const Bitmap bitmap(side, side);
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(desktop));
    const Owned<HBRUSH, DeleteObject> brush(CreateSolidBrush(color));
    if (!bitmap.handle || !memory || !SelectObject(memory.get(), bitmap.handle.get())) {
        return {};
    }
    const RECT whole{0, 0, side, side};
    FillRect(memory.get(), &whole, brush.get());
    DrawIconEx(memory.get(), 0, 0, pointer, 0, 0, 0, nullptr, DI_NORMAL);
    GdiFlush();
    const auto* const pixels = static_cast<const std::uint32_t*>(bitmap.pixels);
    return {pixels, pixels + static_cast<std::size_t>(side) * static_cast<std::size_t>(side)};
}

// Null if Windows doesn't tell.
std::shared_ptr<const PointerShape> shapeOf(HCURSOR pointer) {
    ICONINFO about{};
    if (!GetIconInfo(pointer, &about)) {
        return nullptr;
    }
    const Owned<HBITMAP, DeleteObject> mask(about.hbmMask);
    const Owned<HBITMAP, DeleteObject> colors(about.hbmColor);
    BITMAP size{};
    GetObjectW(mask.get(), sizeof size, &size);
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
            return nullptr;
        }
        return shape;
    }
    const int side = std::max<int>(size.bmWidth, size.bmHeight);
    const std::unique_ptr<HDC, ScreenDcReleaser> desktop(GetDC(nullptr));
    const auto black = drawnOver(desktop.get(), pointer, side, RGB(0, 0, 0));
    const auto white = drawnOver(desktop.get(), pointer, side, RGB(255, 255, 255));
    if (black.empty() || white.empty()) {
        return nullptr;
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
    return shape;
}

}  // namespace

Pointer GdiPointer::operator()(const Rect& screen, bool withShape) {
    CURSORINFO about{};
    about.cbSize = sizeof about;
    if (!GetCursorInfo(&about) || (about.flags & CURSOR_SHOWING) == 0 || !screen.contains({about.ptScreenPos.x, about.ptScreenPos.y})) {
        return {};
    }
    if (!withShape) {
        return {.shape = {}, .corner = {}, .visible = true};
    }
    // The ordinary arrow keeps its handle even when somebody makes it larger.
    constexpr Time GoodFor = std::chrono::seconds(1);
    const Time time = now();
    if (!shape_ || about.hCursor != known_ || time - readAt_ > GoodFor) {
        auto shape = shapeOf(about.hCursor);
        if (!shape_ || !shape || *shape != *shape_) {
            shape_ = std::move(shape);
        }
        known_ = about.hCursor;
        readAt_ = time;
    }
    if (!shape_) {
        return {};
    }
    return {.shape = shape_,
            .corner = {about.ptScreenPos.x - shape_->hotspot.x - screen.left, about.ptScreenPos.y - shape_->hotspot.y - screen.top},
            .visible = true};
}

Pointer pointerWithGdi(const Rect& screen) { return GdiPointer()(screen); }

Image readWithGdi(const Rect& area) {
    const int width = area.width();
    const int height = area.height();
    const std::unique_ptr<HDC, ScreenDcReleaser> desktop(GetDC(nullptr));
    // Declared before the DC that holds it, so it goes after it.
    const Bitmap bitmap(width, height);
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(desktop.get()));
    const bool isRead = desktop && bitmap.handle && memory && SelectObject(memory.get(), bitmap.handle.get()) &&
                        BitBlt(memory.get(), 0, 0, width, height, desktop.get(), area.left, area.top, SRCCOPY);
    const DWORD error = GetLastError();
    GdiFlush();
    // Asked afterwards, so that it also holds if the PC was locked in the middle. Mostly GDI says that all
    // went well.
    if (!isDesktopShown()) {
        throw ScreenTaken(isPcLocked());
    }
    if (!isRead) {
        SetLastError(error);
        throwLastError("reading the desktop with GDI");
    }
    const std::size_t stride = static_cast<std::size_t>(width) * Image::BytesPerPixel;
    Image image = Image::fromRows(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                                  {static_cast<const std::byte*>(bitmap.pixels), stride * static_cast<std::size_t>(height)}, stride);
    for (std::size_t i = Image::BytesPerPixel - 1; i < image.pixels().size(); i += Image::BytesPerPixel) {
        image.pixels()[i] = std::byte{0xFF};  // GDI leaves nothing there
    }
    return image;
}

}  // namespace snip::capture
