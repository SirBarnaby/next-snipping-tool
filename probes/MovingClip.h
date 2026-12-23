#pragma once

#include "Photo.h"
#include "Timing.h"

#include "win/Handle.h"

#include <windows.h>

#include <dwmapi.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>

// Something that moves on the screen, so that a recording has work: a made-up photo that slides
// along in a small window above the taskbar, a new picture each time the screen shows one.
//
// It never takes the focus or a click, and isn't on the taskbar. It runs in a process of its own
// and ends after 15 seconds, whatever becomes of the probe that started it.
namespace probe {

inline constexpr wchar_t ClipWindow[] = L"SnippingMovingClip";
inline constexpr int ClipWidth = 800;
inline constexpr int ClipHeight = 450;
inline constexpr auto ClipLasts = std::chrono::seconds(15);
// A square in its upper left corner always has this color, so that a recording can be checked for it.
inline constexpr std::uint32_t ClipMark = 0xC81EB4;
inline constexpr int ClipMarkSide = 24;

// Unseen, it does everything else as well.
inline int showMovingClip(bool isUnseen) {
    std::thread([] {
        std::this_thread::sleep_for(ClipLasts);
        ExitProcess(0);
    }).detach();

    constexpr int Longest = 400;  // pixels that it slides along, and back again
    const Image photo = madeUpPhoto(ClipWidth + Longest, ClipHeight + Longest / 4, 10);
    WNDCLASSW description{};
    description.lpfnWndProc = [](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
        return message == WM_NCHITTEST ? HTTRANSPARENT : DefWindowProcW(window, message, wide, data);
    };
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = ClipWindow;
    RegisterClassW(&description);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND const window = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, ClipWindow, L"", WS_POPUP,
        work.right - ClipWidth - 16, work.bottom - ClipHeight - 16, ClipWidth, ClipHeight, nullptr, nullptr,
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
    format.bmiHeader = {sizeof(BITMAPINFOHEADER), static_cast<LONG>(photo.width()), -static_cast<LONG>(photo.height()), 1, 32,
                        BI_RGB, 0, 0, 0, 0, 0};
    HBRUSH const mark = CreateSolidBrush(RGB(ClipMark >> 16 & 0xFF, ClipMark >> 8 & 0xFF, ClipMark & 0xFF));
    HDC const screen = GetDC(window);
    HDC const memory = CreateCompatibleDC(screen);
    void* bits = nullptr;
    HBITMAP const whole = CreateDIBSection(memory, &format, DIB_RGB_COLORS, &bits, nullptr, 0);
    std::memcpy(bits, photo.pixels().data(), photo.pixels().size());
    SelectObject(memory, whole);
    HDC const nextFrame = CreateCompatibleDC(screen);
    SelectObject(nextFrame, CreateCompatibleBitmap(screen, ClipWidth, ClipHeight));

    const auto start = std::chrono::steady_clock::now();
    int frames = 0;
    while (std::chrono::steady_clock::now() - start < ClipLasts - std::chrono::milliseconds(500)) {
        const int along = std::abs(frames * 3 % (2 * Longest) - Longest);
        BitBlt(nextFrame, 0, 0, ClipWidth, ClipHeight, memory, along, along / 4, SRCCOPY);
        const RECT corner{0, 0, ClipMarkSide, ClipMarkSide};
        FillRect(nextFrame, &corner, mark);
        BitBlt(screen, 0, 0, ClipWidth, ClipHeight, nextFrame, 0, 0, SRCCOPY);
        DwmFlush();  // until the screen has shown it
        ++frames;
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    }
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
    std::printf("moving clip: %d pictures in %.1f s, %.1f a second\n", frames, took.count(), frames / took.count());
    std::fflush(stdout);
    DestroyWindow(window);
    return 0;
}

}  // namespace probe
