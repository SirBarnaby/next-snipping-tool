#include "ui/PinHint.h"

#include "text/Text.h"
#include "ui/Paint.h"
#include "ui/Sample.h"
#include "win/Dpi.h"
#include "win/HiddenWindow.h"
#include "win/OutOfPictures.h"

#include <dwmapi.h>

#include <algorithm>
#include <cmath>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPinHint";

// Longer for whoever has told Windows that they need more time to read.
std::chrono::milliseconds stay() noexcept {
    constexpr std::chrono::seconds Least{8};
    return std::max(Least, notificationsStay());
}

PinHintLayout layOutAt(HWND pin, Fonts& fonts, int textPercent) {
    RECT place{};
    GetWindowRect(pin, &place);
    HMONITOR const screen = MonitorFromWindow(pin, MONITOR_DEFAULTTONEAREST);
    MONITORINFO about{};
    about.cbSize = sizeof about;
    GetMonitorInfoW(screen, &about);
    const RECT& work = about.rcWork;
    return layOutPinHint({.pin = {place.left, place.top, place.right, place.bottom},
                          .screen = {work.left, work.top, work.right, work.bottom},
                          .words = Text::FirstPin,
                          .dpi = dpiOf(screen),
                          .textPercent = textPercent},
                         [&](std::wstring_view words, int size, int width) { return fonts.measure(words, size, width); });
}

}  // namespace

PinHint::PinHint(HWND pin, Fonts& fonts, const WindowsLook& look, bool isUnseen)
    : layout_(layOutAt(pin, fonts, look.textPercent)),
      picture_(drawImage({layout_.place.width(), layout_.place.height()}, fonts,
                         [&](const Canvas& canvas, ID2D1RenderTarget&) { paint(canvas, layout_, {.palette = look.windows, .accent = look.accent}); })),
      moves_(look.animations),
      eachRedraw_([this] { redrawn(); }),
      timeUp_([this] { go(); }) {
    WNDCLASSW description{};
    description.lpfnWndProc = windowProcOf<PinHint, &PinHint::handle>;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    const Rect& place = layout_.place;
    window_.reset(CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WindowClass, L"", WS_POPUP,
                                  place.left, place.top, place.width(), place.height(), nullptr, nullptr, description.hInstance, nullptr));
    if (!window_) {
        throwLastError("a window for a hint");
    }
    SetWindowLongPtrW(window_.get(), GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    SetLayeredWindowAttributes(window_.get(), 0, 0, LWA_ALPHA);
    keepOutOfPictures(window_.get());
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window_.get(), DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (isUnseen) {
        require(DwmSetWindowAttribute(window_.get(), DWMWA_CLOAK, &yes, sizeof yes), "DWMWA_CLOAK");
    }
    automation_ = std::make_unique<WindowAutomation>(window_.get(), WM_APP, layout_.said);
    ShowWindow(window_.get(), SW_SHOWNOACTIVATE);
    fade(motion::hint::Comes);
    timeUp_.set(stay());
    automation_->say(layout_.said);
}

PinHint::~PinHint() {
    SetWindowLongPtrW(window_.get(), GWLP_USERDATA, 0);
}

void PinHint::go() {
    if (!isGoing_) {
        isGoing_ = true;
        timeUp_.stop();
        fade(motion::hint::Goes);
    }
}

void PinHint::fade(const motion::Path& opacity) {
    opacity_.go(opacity.onlyIf(moves_), now());
    redrawn();
    if (opacity_.isMoving(now())) {
        eachRedraw_.start();
    }
}

void PinHint::redrawn() {
    const Time time = now();
    SetLayeredWindowAttributes(window_.get(), 0, static_cast<BYTE>(std::lround(255 * opacity_.at(time))), LWA_ALPHA);
    if (!opacity_.isMoving(time)) {
        eachRedraw_.stop();
        if (isGoing_) {
            ShowWindow(window_.get(), SW_HIDE);
        }
    }
}

LRESULT PinHint::handle(UINT message, WPARAM wide, LPARAM data) {
    switch (message) {
        case WM_PAINT: {
            PAINTSTRUCT about{};
            HDC const device = BeginPaint(window_.get(), &about);
            BITMAPINFO how{};
            how.bmiHeader = {sizeof(BITMAPINFOHEADER), static_cast<LONG>(picture_.width()), -static_cast<LONG>(picture_.height()), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
            SetDIBitsToDevice(device, 0, 0, picture_.width(), picture_.height(), 0, 0, 0, picture_.height(), picture_.pixels().data(), &how, DIB_RGB_COLORS);
            EndPaint(window_.get(), &about);
            return 0;
        }
        case WM_GETOBJECT: return automation_ ? automation_->answer(wide, data) : 0;
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED: go(); return 0;  // the pin may be elsewhere now
        default: return DefWindowProcW(window_.get(), message, wide, data);
    }
}

}  // namespace snip::ui
