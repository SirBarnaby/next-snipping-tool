#include "win/CrossPointer.h"

#include "core/Rect.h"
#include "theme/AccentLine.h"
#include "win/Bitmap.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace snip {

namespace {

// How large Windows' own cross is on a screen with this scaling.
int sizeFor(unsigned dpi) {
    const int usual = GetSystemMetrics(SM_CXCURSOR);
    int size = usual;
    if (ICONINFO about{}; GetIconInfo(LoadCursorW(nullptr, IDC_CROSS), &about)) {
        const Owned<HBITMAP, DeleteObject> mask(about.hbmMask);
        const Owned<HBITMAP, DeleteObject> colors(about.hbmColor);
        if (BITMAP bitmap{}; GetObjectW(mask.get(), sizeof bitmap, &bitmap) != 0) {
            size = std::max<int>(size, bitmap.bmWidth);
        }
    }
    return MulDiv(size, GetSystemMetricsForDpi(SM_CXCURSOR, dpi), usual);
}

Owned<HCURSOR, DestroyCursor> cursorOf(const Image& picture, int crossing) {
    const int size = static_cast<int>(picture.width());
    const Bitmap colors(size, size);
    // Windows goes by the colors' own alpha. The mask is for where it can't.
    const int stride = (size + 15) / 16 * 2;
    std::vector<std::uint8_t> bits(static_cast<std::size_t>(stride) * static_cast<std::size_t>(size));
    const auto* const pixels = reinterpret_cast<const std::uint32_t*>(picture.pixels().data());
    for (int i = 0; i < size * size; ++i) {
        if (pixels[i] == 0) {
            bits[static_cast<std::size_t>(i / size * stride + i % size / 8)] |= static_cast<std::uint8_t>(0x80 >> i % size % 8);
        }
    }
    const Owned<HBITMAP, DeleteObject> mask(CreateBitmap(size, size, 1, 1, bits.data()));
    if (!colors.handle || !mask) {
        return {};
    }
    std::memcpy(colors.pixels, picture.pixels().data(), picture.pixels().size());
    ICONINFO about{.fIcon = FALSE,
                   .xHotspot = static_cast<DWORD>(crossing),
                   .yHotspot = static_cast<DWORD>(crossing),
                   .hbmMask = mask.get(),
                   .hbmColor = colors.handle.get()};
    // It has the size for its screen already. Windows 10 leaves it at that, and Windows 11 has to be told.
    using Scale = UINT(WINAPI*)(UINT);
    static const auto scale = reinterpret_cast<Scale>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadCursorCreationScaling"));
    constexpr UINT Never = 1;
    const UINT before = scale ? scale(Never) : 0;
    Owned<HCURSOR, DestroyCursor> cursor(CreateIconIndirect(&about));
    if (scale) {
        scale(before);
    }
    return cursor;
}

}  // namespace

Image crossPicture(int size, int width, look::Color line) {
    Image picture(static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(size));
    auto* const pixels = reinterpret_cast<std::uint32_t*>(picture.pixels().data());
    // Windows' own has 24 of 32 pixels, with lines 2 pixels wide. Ours are thinner, because edges come beside
    // them, and lie exactly on the guide lines.
    const int thick = std::max(width, (size + 16) / 32);
    const int arm = (size * 24 / 32 - thick + 1) / 2 - 2 * look::EdgeWidth;
    const int from = crossingIn(size) - (thick - width) / 2;
    const auto draw = [&](int grown, look::Color color) {
        const Rect across{from - arm - grown, from - grown, from + thick + arm + grown, from + thick + grown};
        const Rect down{across.top, across.left, across.bottom, across.right};
        for (const Rect& part : {across, down}) {
            for (int y = std::max(part.top, 0); y < std::min(part.bottom, size); ++y) {
                std::fill(pixels + y * size + std::max(part.left, 0), pixels + y * size + std::min(part.right, size),
                          0xFF000000U | static_cast<std::uint32_t>(color.red) << 16 | static_cast<std::uint32_t>(color.green) << 8 | color.blue);
            }
        }
    };
    draw(2 * look::EdgeWidth, look::DoubleOutline::OuterColor);
    draw(look::EdgeWidth, look::DoubleOutline::InnerColor);
    draw(0, line);
    return picture;
}

HCURSOR CrossPointer::get(look::Color line, unsigned dpi) {
    constexpr ULONGLONG GoodForMs = 1000;
    const ULONGLONG time = GetTickCount64();
    if (made_ && line == line_ && dpi == dpi_ && time - lookedAt_ < GoodForMs) {
        return made_.get();
    }
    lookedAt_ = time;
    dpi_ = dpi;
    const int size = sizeFor(dpi);
    const int width = look::scaled(look::LineWidth, dpi);
    if (!made_ || line != line_ || size != size_ || width != width_) {
        made_ = cursorOf(crossPicture(size, width, line), crossingIn(size));
        line_ = line;
        size_ = size;
        width_ = width;
    }
    return made_ ? made_.get() : LoadCursorW(nullptr, IDC_CROSS);
}

}  // namespace snip
