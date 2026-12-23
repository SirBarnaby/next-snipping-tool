#pragma once

#include "Photo.h"
#include "Timing.h"

#include "core/Rect.h"
#include "win/Clock.h"

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <chrono>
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
// It never takes the focus or a click, and isn't on the taskbar. It runs in a process of its own
// and ends after 15 seconds or whatever it is told, whatever becomes of the probe that started it.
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
inline constexpr int ClockWidth = (ClockDigits + 2) * Square;

using snip::Rect;

inline void fill(Image& image, const Rect& place, std::uint32_t color) {
    for (int y = place.top; y < place.bottom; ++y) {
        auto* const row = reinterpret_cast<std::uint32_t*>(image.row(static_cast<std::uint32_t>(y)).data());
        std::fill(row + place.left, row + place.right, 0xFF000000 | color);
    }
}

inline Image photoForClip() { return madeUpPhoto(ClipWidth + ClipSlides, PhotoHeight + ClipSlides / 4, 10); }

// One picture of the clip, with its upper left corner there.
inline void paintClip(Image& into, int left, int top, const Image& photo, int frame, snip::Time time) {
    const int along = std::abs(frame * 3 % (2 * ClipSlides) - ClipSlides);
    for (int y = 0; y < PhotoHeight; ++y) {
        const auto from = photo.row(static_cast<std::uint32_t>(y + along / 4)).subspan(static_cast<std::size_t>(along) * 4, ClipWidth * 4);
        std::ranges::copy(from, into.row(static_cast<std::uint32_t>(top + y)).begin() + left * 4);
    }
    fill(into, {left, top + PhotoHeight, left + ClipWidth, top + ClipHeight}, StripColor);
    const auto hundredths = static_cast<std::uint32_t>(time / std::chrono::milliseconds(10));
    for (int i = 0; i < ClockDigits + 2; ++i) {
        const bool isMark = i == 0 || i == ClockDigits + 1;
        const std::uint32_t digit = hundredths >> (i - 1 & 31) & 1 ? 0xFFFFFF : 0x000000;
        fill(into, {left + i * Square, top, left + (i + 1) * Square, top + Square}, isMark ? ClipMark : digit);
    }
}

struct ClockReading {
    std::optional<std::uint32_t> hundredths;  // the lowest 16 digits. Nothing if the clock isn't there
    int largestError = 0;                     // of any color in it, in steps of 255
};

// What the clock says in a picture, whose corner is there.
inline ClockReading readClock(const Image& image, int left, int top) {
    const auto channelsAt = [&](int square) {
        const auto pixel = image.row(static_cast<std::uint32_t>(top + Square / 2)).subspan(static_cast<std::size_t>(left + square * Square + Square / 2) * 4, 3);
        return std::array{std::to_integer<int>(pixel[2]), std::to_integer<int>(pixel[1]), std::to_integer<int>(pixel[0])};
    };
    const auto error = [&](const std::array<int, 3>& is, std::uint32_t wanted) {
        return std::max({std::abs(is[0] - static_cast<int>(wanted >> 16 & 0xFF)), std::abs(is[1] - static_cast<int>(wanted >> 8 & 0xFF)),
                         std::abs(is[2] - static_cast<int>(wanted & 0xFF))});
    };
    ClockReading reading{.hundredths = 0};
    for (int i = 0; i < ClockDigits + 2; ++i) {
        const auto is = channelsAt(i);
        const bool isMark = i == 0 || i == ClockDigits + 1;
        const bool isOne = !isMark && is[1] >= 128;
        reading.largestError = std::max(reading.largestError, error(is, isMark ? ClipMark : isOne ? 0xFFFFFF : 0));
        *reading.hundredths |= isOne ? 1U << (i - 1) : 0U;
    }
    constexpr int StillThatColor = 48;
    if (reading.largestError > StillThatColor) {
        reading.hundredths.reset();
    }
    return reading;
}

// Unseen, it does everything else as well. Without a corner it is at the lower right.
inline int showMovingClip(bool isUnseen, std::chrono::seconds lasts = ClipLasts, std::optional<snip::Point> corner = std::nullopt) {
    std::thread([lasts] {
        std::this_thread::sleep_for(lasts);
        ExitProcess(0);
    }).detach();

    const Image photo = photoForClip();
    WNDCLASSW description{};
    description.lpfnWndProc = [](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
        return message == WM_NCHITTEST ? HTTRANSPARENT : DefWindowProcW(window, message, wide, data);
    };
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = ClipWindow;
    RegisterClassW(&description);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const snip::Point at = corner.value_or(snip::Point{work.right - ClipWidth - 16, work.bottom - ClipHeight - 16});
    HWND const window = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, ClipWindow, L"", WS_POPUP,
        at.x, at.y, ClipWidth, ClipHeight, nullptr, nullptr,
        description.hInstance, nullptr);
    if (!window) {
        return 1;
    }
    if (isUnseen) {
        const BOOL yes = TRUE;
        DwmSetWindowAttribute(window, DWMWA_CLOAK, &yes, sizeof yes);
    }
    SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
    ShowWindow(window, SW_SHOWNOACTIVATE);

    BITMAPINFO format{};
    format.bmiHeader = {sizeof(BITMAPINFOHEADER), ClipWidth, -ClipHeight, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    HDC const screen = GetDC(window);
    HDC const memory = CreateCompatibleDC(screen);
    void* bits = nullptr;
    SelectObject(memory, CreateDIBSection(memory, &format, DIB_RGB_COLORS, &bits, nullptr, 0));

    Image picture(ClipWidth, ClipHeight);
    const auto start = snip::now();
    int frames = 0;
    while (snip::now() - start < lasts - std::chrono::milliseconds(500)) {
        paintClip(picture, 0, 0, photo, frames, snip::now());
        std::memcpy(bits, picture.pixels().data(), picture.pixels().size());
        BitBlt(screen, 0, 0, ClipWidth, ClipHeight, memory, 0, 0, SRCCOPY);
        DwmFlush();  // until the screen has shown it
        ++frames;
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    }
    const std::chrono::duration<double> took = snip::now() - start;
    std::printf("moving clip: %d pictures in %.1f s, %.1f a second\n", frames, took.count(), frames / took.count());
    std::fflush(stdout);
    DestroyWindow(window);
    return 0;
}

}  // namespace probe
