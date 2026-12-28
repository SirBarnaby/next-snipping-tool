#include "ui/PinShadow.h"

#include "theme/Look.h"
#include "win/Bitmap.h"
#include "win/Com.h"

#include <dwmapi.h>

#include <cstring>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPinShadow";

BLENDFUNCTION blendOf(int opacity) {
    return {AC_SRC_OVER, 0, static_cast<BYTE>(opacity * 255 / 100), AC_SRC_ALPHA};
}

ShadowStyle styleFor(HWND pin) {
    const unsigned dpi = GetDpiForWindow(pin);
    return {.blur = look::scaled(look::pin::ShadowBlur, dpi), .down = look::scaled(look::pin::ShadowDown, dpi), .strength = look::pin::ShadowStrength};
}

}  // namespace

PinShadow::PinShadow(HWND pin, bool isUnseen) : pin_(pin) {
    WNDCLASSW description{};
    description.lpfnWndProc = DefWindowProcW;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    // It can't be activated, which also keeps it out of Alt+Tab where the pin is there.
    const auto desktops = static_cast<DWORD>(GetWindowLongPtrW(pin, GWL_EXSTYLE)) & WS_EX_TOOLWINDOW;
    window_.reset(CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST | desktops, WindowClass, L"", WS_POPUP,
                                  0, 0, 1, 1, GetWindow(pin, GW_OWNER), nullptr, description.hInstance, nullptr));
    if (!window_) {
        throwLastError("a window for a shadow");
    }
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window_.get(), DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (isUnseen) {
        require(DwmSetWindowAttribute(window_.get(), DWMWA_CLOAK, &yes, sizeof yes), "DWMWA_CLOAK");
    }
}

void PinShadow::draw(int width, int height, const std::shared_ptr<const Image>& shape, int opacity) {
    const ShadowStyle style = styleFor(pin_);
    if (drawn_ == Rect{0, 0, width, height} && shape_ == shape && style_ == style) {
        fade(opacity);
        follow();
        return;
    }
    const Image picture = shadowOf(width, height, style, shape.get());
    SIZE size{static_cast<LONG>(picture.width()), static_cast<LONG>(picture.height())};
    const Bitmap bitmap(size.cx, size.cy);
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(nullptr));
    if (!bitmap.handle || !memory) {
        throwLastError("memory for a shadow");
    }
    std::memcpy(bitmap.pixels, picture.pixels().data(), picture.pixels().size());
    const HGDIOBJ before = SelectObject(memory.get(), bitmap.handle.get());
    POINT start{};
    BLENDFUNCTION blend = blendOf(opacity);
    const BOOL worked = UpdateLayeredWindow(window_.get(), nullptr, nullptr, &size, memory.get(), &start, 0, &blend, ULW_ALPHA);
    SelectObject(memory.get(), before);
    if (!worked) {
        throwLastError("UpdateLayeredWindow");
    }
    style_ = style;
    drawn_ = {0, 0, width, height};
    shape_ = shape;
    follow();
}

void PinShadow::fade(int opacity) const {
    BLENDFUNCTION blend = blendOf(opacity);
    UpdateLayeredWindow(window_.get(), nullptr, nullptr, nullptr, nullptr, nullptr, 0, &blend, ULW_ALPHA);
}

void PinShadow::follow() const {
    RECT place{};
    GetWindowRect(pin_, &place);
    // Not above anything that lies over the pin
    SetWindowPos(window_.get(), pin_, place.left - style_.margin(), place.top - style_.margin(), 0, 0,
                 SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | (IsWindowVisible(pin_) ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

}  // namespace snip::ui
