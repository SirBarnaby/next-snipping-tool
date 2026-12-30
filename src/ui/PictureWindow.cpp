#include "ui/PictureWindow.h"

#include <dwmapi.h>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPicture";

LRESULT CALLBACK handle(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    return message == WM_NCHITTEST ? HTTRANSPARENT : DefWindowProcW(window, message, wide, data);
}

}  // namespace

Owned<HWND, DestroyWindow> makePictureWindow(const Rect& place, Clicks clicks, bool unseen) {
    WNDCLASSW description{};
    description.lpfnWndProc = handle;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    // Windows lets the mouse through to other programs only with both of these styles.
    const DWORD through = clicks == Clicks::GoToAnyone ? WS_EX_LAYERED | WS_EX_TRANSPARENT : 0;
    Owned<HWND, DestroyWindow> window(CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | through,
                                                      WindowClass, L"", WS_POPUP, place.left, place.top, place.width(), place.height(), nullptr,
                                                      nullptr, description.hInstance, nullptr));
    if (!window) {
        throwLastError("a window for a picture");
    }
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window.get(), DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (unseen) {
        DwmSetWindowAttribute(window.get(), DWMWA_CLOAK, &yes, sizeof yes);
    }
    return window;
}

}  // namespace snip::ui
