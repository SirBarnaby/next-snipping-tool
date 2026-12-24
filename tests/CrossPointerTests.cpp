// Makes the pointers, and never shows one.

#include "Check.h"
#include "Printed.h"
#include "theme/AccentLine.h"
#include "win/CrossPointer.h"

#include <cstdint>

using namespace snip;

namespace {

constexpr look::Color Blue = look::rgb(0x0078D7);
constexpr std::uint32_t Accent = 0xFF0078D7;
constexpr std::uint32_t White = 0xFFFFFFFF;
constexpr std::uint32_t Black = 0xFF000000;

void pointsWithAnEdgeAllAround() {
    for (const auto& [size, width] : {std::pair(32, 1), std::pair(48, 2), std::pair(64, 2), std::pair(96, 3), std::pair(256, 1)}) {
        const Image picture = crossPicture(size, width, Blue);
        const int middle = crossingIn(size);
        const auto at = [&](int x, int y) { return test::pixelOf(picture, x, y); };
        // It lies on the guide lines, which start at that pixel, and hides them there.
        for (int i = 0; i < width; ++i) {
            CHECK(at(middle + i, middle) == Accent && at(middle, middle + i) == Accent && at(middle + i, middle - size / 4) == Accent);
        }
        // From the line outwards: white and then black, one pixel each. Then nothing.
        const int beside = middle - size / 4;
        int left = middle;
        while (at(left, beside) == Accent) {
            --left;
        }
        CHECK(at(left, beside) == White && at(left - 1, beside) == Black && at(left - 2, beside) == 0);
        int right = middle;
        while (at(right, beside) == Accent) {
            ++right;
        }
        CHECK(at(right, beside) == White && at(right + 1, beside) == Black && at(right + 2, beside) == 0);
        CHECK(right - left - 1 >= width && right - left - 1 <= std::max(width, size / 16));
        // About as long as Windows' own, which leaves an eighth free at each end, and never cut off.
        int top = 0;
        while (at(middle, top) == 0) {
            ++top;
        }
        CHECK(std::abs(top - size / 8) <= 1 && at(middle, top) == Black && at(middle, top + 1) == White && at(middle, top + 2) == Accent);
        int bottom = size - 1;
        while (at(middle, bottom) == 0) {
            --bottom;
        }
        CHECK(bottom < size - 1 && at(middle, bottom) == Black && at(middle, bottom - 2) == Accent);
        CHECK(at(0, 0) == 0 && at(size - 1, size - 1) == 0);
    }
}

void isAsLargeAsWindowsOwn() {
    CrossPointer cross;
    HCURSOR const made = cross.get(Blue, 96);
    CHECK(made && made != LoadCursorW(nullptr, IDC_CROSS));
    const auto sizeOf = [](HCURSOR cursor, bool isOwn) {
        ICONINFO about{};
        CHECK(GetIconInfo(cursor, &about) && !about.fIcon);
        const Owned<HBITMAP, DeleteObject> mask(about.hbmMask);
        const Owned<HBITMAP, DeleteObject> colors(about.hbmColor);
        BITMAP bitmap{};
        GetObjectW(mask.get(), sizeof bitmap, &bitmap);
        CHECK(!isOwn || (colors && static_cast<int>(about.xHotspot) == crossingIn(bitmap.bmWidth) && about.yHotspot == about.xHotspot));
        return static_cast<int>(bitmap.bmWidth);
    };
    const int usual = sizeOf(made, true);
    CHECK(usual == MulDiv(sizeOf(LoadCursorW(nullptr, IDC_CROSS), false), GetSystemMetricsForDpi(SM_CXCURSOR, 96), GetSystemMetrics(SM_CXCURSOR)));
    CHECK(cross.get(Blue, 96) == made);  // there is no need for another
    CHECK(sizeOf(cross.get(Blue, 192), true) == 2 * usual);
    CHECK(sizeOf(cross.get(look::rgb(0xFFB900), 144), true) == usual * 3 / 2);
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    pointsWithAnEdgeAllAround();
    isAsLargeAsWindowsOwn();
    return test::checkResult();
}
