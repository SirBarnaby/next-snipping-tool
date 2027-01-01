#pragma once

#include <windows.h>

namespace probe {

// A plain window behind ours, for one that is see-through: nothing of what is open can show through it.
// It goes from blue to sand, so that it can be told whether the window in front lets it through.
class PlainGround {
public:
    explicit PlainGround(const RECT& area) {
        const WNDCLASSW description{.lpfnWndProc = handle, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"SnippingPlainGround"};
        RegisterClassW(&description);
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, description.lpszClassName, L"", WS_POPUP, area.left,
                                  area.top, area.right - area.left, area.bottom - area.top, nullptr, nullptr, description.hInstance, nullptr);
        ShowWindow(window_, SW_SHOWNOACTIVATE);
        UpdateWindow(window_);
    }
    ~PlainGround() { DestroyWindow(window_); }
    PlainGround(const PlainGround&) = delete;
    PlainGround& operator=(const PlainGround&) = delete;
    PlainGround(PlainGround&&) = delete;
    PlainGround& operator=(PlainGround&&) = delete;

private:
    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM first, LPARAM second) {
        if (message == WM_ERASEBKGND) {
            constexpr int Bands = 64;
            RECT room{};
            GetClientRect(window, &room);
            for (int i = 0; i < Bands; ++i) {
                const auto between = [&](int from, int to) { return from + (to - from) * i / (Bands - 1); };
                const RECT band{room.right * i / Bands, 0, room.right * (i + 1) / Bands, room.bottom};
                const HBRUSH color = CreateSolidBrush(RGB(between(0, 240), between(90, 200), between(180, 120)));
                FillRect(reinterpret_cast<HDC>(first), &band, color);
                DeleteObject(color);
            }
            return 1;
        }
        return DefWindowProcW(window, message, first, second);
    }

    HWND window_ = nullptr;
};

}  // namespace probe
