#include "ui/PictureWindow.h"

#include "win/OutOfPictures.h"

#include <dwmapi.h>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPicture";

LRESULT CALLBACK handle(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    return message == WM_NCHITTEST ? HTTRANSPARENT : DefWindowProcW(window, message, wide, data);
}

}  // namespace

Owned<HWND, DestroyWindow> makePictureWindow(const Rect& place, bool unseen) {
    WNDCLASSW description{};
    description.lpfnWndProc = handle;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    Owned<HWND, DestroyWindow> window(CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, WindowClass,
                                                      L"", WS_POPUP, place.left, place.top, place.width(), place.height(), nullptr, nullptr,
                                                      description.hInstance, nullptr));
    if (!window) {
        throwLastError("a window for a picture");
    }
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window.get(), DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (unseen) {
        DwmSetWindowAttribute(window.get(), DWMWA_CLOAK, &yes, sizeof yes);
    } else {
        markOutOfPictures(window.get());
    }
    return window;
}

HWND above(HWND window) noexcept {
    HWND const next = GetWindow(window, GW_HWNDPREV);
    return next && (GetWindowLongPtrW(next, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 ? next : HWND_TOPMOST;
}

void putBehind(HWND picture, HWND other) noexcept {
    SetWindowPos(picture, other, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void putRightAbove(HWND picture, HWND window) noexcept {
    // Mostly that is only the picture itself, which is new, and then it is right.
    if (HWND const next = above(window); next != picture) {
        putBehind(picture, next);
    }
}

}  // namespace snip::ui
