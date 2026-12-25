#pragma once

#include "Photo.h"
#include "Timing.h"

#include "core/Rect.h"
#include "win/Clock.h"

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <thread>

// Something that moves on the screen, so that a recording has work: a made-up photo that slides
// along in a small window above the taskbar, a new picture each time the screen shows one.
//
// So that the recording can be checked, it has a clock in its upper left corner, made of black and
// white squares, and a strip below that always has the same color.
//
// ShownClip.h shows it. It runs in a process of its own and ends after 15 seconds or whatever it is told,
// whatever becomes of the probe that started it.
namespace probe {

inline constexpr wchar_t ClipWindow[] = L"SnippingMovingClip";
inline constexpr int ClipWidth = 800;
inline constexpr int PhotoHeight = 450;
inline constexpr int StripHeight = 180;
inline constexpr int ClipHeight = PhotoHeight + StripHeight;
inline constexpr int ClipSlides = 400;  // pixels that the photo slides along, and back again
inline constexpr auto ClipLasts = std::chrono::seconds(15);

inline constexpr std::uint32_t StripColor = 0x35608F;  // not green, which the editor marks things with
// The clock lies between two squares of this color.
inline constexpr std::uint32_t ClipMark = 0xC81EB4;
inline constexpr int Square = 24;
inline constexpr int ClockDigits = 16;
inline constexpr int ClockSquares = ClockDigits + 3;  // a check on the digits, and both marks
inline constexpr int ClockWidth = ClockSquares * Square;

using snip::Rect;

inline void fill(Image& image, const Rect& place, std::uint32_t color) {
    for (int y = place.top; y < place.bottom; ++y) {
        auto* const row = reinterpret_cast<std::uint32_t*>(image.row(static_cast<std::uint32_t>(y)).data());
        std::fill(row + place.left, row + place.right, 0xFF000000 | color);
    }
}

inline Image photoForClip() { return madeUpPhoto(ClipWidth + ClipSlides, PhotoHeight + ClipSlides / 4, 10); }

// The digits as they are shown, with the check after them. It is 1 if an even number of them is. So a
// clock that something lies on can't be read, instead of being read wrong.
constexpr std::uint32_t withCheck(std::uint32_t hundredths) {
    const std::uint32_t digits = hundredths & ((1U << ClockDigits) - 1);
    return std::popcount(digits) % 2 == 0 ? digits | 1U << ClockDigits : digits;
}

// One picture of the clip, with its upper left corner there.
inline void paintClip(Image& into, int left, int top, const Image& photo, int frame, snip::Time time) {
    // One more than there and back, so that it doesn't come past the same places. With its clock hidden, two
    // frames from just before and just after a turn would be the same, and the editor makes one of them.
    const int along = std::abs(frame * 3 % (2 * ClipSlides + 1) - ClipSlides);
    for (int y = 0; y < PhotoHeight; ++y) {
        const auto from = photo.row(static_cast<std::uint32_t>(y + along / 4)).subspan(static_cast<std::size_t>(along) * 4, ClipWidth * 4);
        std::ranges::copy(from, into.row(static_cast<std::uint32_t>(top + y)).begin() + left * 4);
    }
    fill(into, {left, top + PhotoHeight, left + ClipWidth, top + ClipHeight}, StripColor);
    const std::uint32_t digits = withCheck(static_cast<std::uint32_t>(time / std::chrono::milliseconds(10)));
    for (int i = 0; i < ClockSquares; ++i) {
        const bool isMark = i == 0 || i == ClockSquares - 1;
        const std::uint32_t color = isMark ? ClipMark : digits >> (i - 1) & 1 ? 0xFFFFFF : 0x000000;
        fill(into, {left + i * Square, top, left + (i + 1) * Square, top + Square}, color);
    }
}

struct ClockReading {
    std::optional<std::uint32_t> hundredths;  // the lowest 16 digits. Nothing if it can't be read
    int largestError = 0;                     // of the color of any square, in steps of 255
};

// How far a pixel is from a color.
inline int errorOf(const Image& image, int x, int y, std::uint32_t wanted) {
    const auto pixel = image.row(static_cast<std::uint32_t>(y)).subspan(static_cast<std::size_t>(x) * 4, 3);
    int error = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        error = std::max(error, std::abs(std::to_integer<int>(pixel[i]) - static_cast<int>(wanted >> 8 * i & 0xFF)));
    }
    return error;
}

// What the clock says in a picture, whose corner is there. The pointer can lie on a part of a square, so
// what most of nine points say is what counts.
inline ClockReading readClock(const Image& image, int left, int top) {
    const auto errorOfMost = [&](int square, std::uint32_t wanted) {
        std::array<int, 9> errors{};
        for (int i = 0; i < 9; ++i) {
            errors[static_cast<std::size_t>(i)] = errorOf(image, left + square * Square + Square * (2 * (i % 3) + 1) / 6, top + Square * (2 * (i / 3) + 1) / 6, wanted);
        }
        std::ranges::sort(errors);
        return errors[4];
    };
    ClockReading reading;
    std::uint32_t digits = 0;
    for (int i = 0; i < ClockSquares; ++i) {
        const bool isMark = i == 0 || i == ClockSquares - 1;
        const int ifOne = errorOfMost(i, isMark ? ClipMark : 0xFFFFFF);
        const int ifZero = isMark ? ifOne : errorOfMost(i, 0x000000);
        reading.largestError = std::max(reading.largestError, std::min(ifOne, ifZero));
        digits |= !isMark && ifOne < ifZero ? 1U << (i - 1) : 0U;
    }
    constexpr int StillThatColor = 48;
    if (const std::uint32_t hundredths = digits & 0xFFFF; reading.largestError <= StillThatColor && digits == withCheck(hundredths)) {
        reading.hundredths = hundredths;
    }
    return reading;
}

// Where something lies on the strip. `strip` is in pixels of the picture.
inline std::optional<Rect> strangerOn(const Image& image, const Rect& strip) {
    constexpr int StillThatColor = 60;
    Rect place{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
    int pixels = 0;
    for (int y = strip.top; y < strip.bottom; ++y) {
        for (int x = strip.left; x < strip.right; ++x) {
            if (errorOf(image, x, y, StripColor) > StillThatColor) {
                place = {std::min(place.left, x), std::min(place.top, y), std::max(place.right, x + 1), std::max(place.bottom, y + 1)};
                ++pixels;
            }
        }
    }
    return pixels >= 20 ? std::optional(place) : std::nullopt;
}

// Where strangerOn() finds a pointer of this shape, seen from the place of the mouse. An arrow points with
// its tip, but the pointer for text with its middle.
inline Rect placeOfShape(HCURSOR shape) {
    constexpr int Side = 512;  // for the largest, with the mouse in the middle
    ICONINFO about{};
    if (!GetIconInfo(shape, &about)) {
        return {};
    }
    DeleteObject(about.hbmMask);
    DeleteObject(about.hbmColor);
    BITMAPINFO format{};
    format.bmiHeader = {sizeof(BITMAPINFOHEADER), Side, -Side, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* pixels = nullptr;
    HDC const memory = CreateCompatibleDC(nullptr);
    HBITMAP const bitmap = CreateDIBSection(memory, &format, DIB_RGB_COLORS, &pixels, nullptr, 0);
    Image image(Side, Side);
    fill(image, {0, 0, Side, Side}, StripColor);
    if (bitmap) {
        HGDIOBJ const before = SelectObject(memory, bitmap);
        std::memcpy(pixels, image.pixels().data(), image.pixels().size());
        DrawIconEx(memory, Side / 2 - static_cast<int>(about.xHotspot), Side / 2 - static_cast<int>(about.yHotspot), shape, 0, 0, 0, nullptr, DI_NORMAL);
        GdiFlush();
        std::memcpy(image.pixels().data(), pixels, image.pixels().size());
        SelectObject(memory, before);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    return strangerOn(image, {0, 0, Side, Side}).value_or(Rect{Side / 2, Side / 2, Side / 2, Side / 2}).moved(-Side / 2, -Side / 2);
}

}  // namespace probe
