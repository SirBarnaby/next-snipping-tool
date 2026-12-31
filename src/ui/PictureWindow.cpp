#include "ui/PictureWindow.h"

#include "win/ClickThrough.h"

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
    Owned<HWND, DestroyWindow> window(CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, WindowClass,
                                                      L"", WS_POPUP, place.left, place.top, place.width(), place.height(), nullptr, nullptr,
                                                      description.hInstance, nullptr));
    if (!window) {
        throwLastError("a window for a picture");
    }
    letMouseThrough(window.get(), clicks == Clicks::GoToAnyone);
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window.get(), DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (unseen) {
        DwmSetWindowAttribute(window.get(), DWMWA_CLOAK, &yes, sizeof yes);
    }
    return window;
}

}  // namespace snip::ui
