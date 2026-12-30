#include "ui/PinShadow.h"

#include "theme/Look.h"
#include "win/Bitmap.h"
#include "win/Com.h"

#include <dwmapi.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPinShadow";

BLENDFUNCTION blendOf(int opacity) {
    return {AC_SRC_OVER, 0, static_cast<BYTE>(opacity * 255 / 100), AC_SRC_ALPHA};
}

// Windows gives its callback nothing to find them by.
thread_local std::vector<const PinShadow*> shadows;

// Windows cloaks what stays on a desktop while another one shows.
bool isOnAnotherDesktop(HWND window) {
    DWORD cloak = 0;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof cloak);
    return (cloak & DWM_CLOAKED_SHELL) != 0;
}

}  // namespace

ShadowStyle PinShadow::styleFor(unsigned dpi) noexcept {
    const auto px = [&](int size) { return look::scaled(size, dpi); };
    return {{{{.blur = px(look::pin::WideBlur), .down = px(look::pin::WideDown), .strength = look::pin::WideStrength},
              {.blur = px(look::pin::NarrowBlur), .down = px(look::pin::NarrowDown), .strength = look::pin::NarrowStrength}}}};
}

PinShadow::PinShadow(HWND pin, bool isUnseen) : pin_(pin) {
    WNDCLASSW description{};
    description.lpfnWndProc = DefWindowProcW;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    // Windows shows a window that can't be activated on every desktop. As a tool window it is at least never in Alt+Tab,
    // and follow() hides it with its pin.
    window_.reset(CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WindowClass, L"", WS_POPUP,
                                  0, 0, 1, 1, GetWindow(pin, GW_OWNER), nullptr, description.hInstance, nullptr));
    if (!window_) {
        throwLastError("a window for a shadow");
    }
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window_.get(), DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (isUnseen) {
        require(DwmSetWindowAttribute(window_.get(), DWMWA_CLOAK, &yes, sizeof yes), "DWMWA_CLOAK");
    }
    shadows.push_back(this);
    hook_.reset(SetWinEventHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED, nullptr, onCloak, GetCurrentProcessId(), GetCurrentThreadId(),
                                WINEVENT_OUTOFCONTEXT));
}

PinShadow::~PinShadow() {
    std::erase(shadows, this);
}

void CALLBACK PinShadow::onCloak(HWINEVENTHOOK hook, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
    // Each shadow has a hook of its own, and they all hear of every pin.
    const auto found = std::ranges::find_if(shadows, [&](const PinShadow* each) { return each->pin_ == window && each->hook_.get() == hook; });
    if (object == OBJID_WINDOW && found != shadows.end()) {
        (*found)->follow();
    }
}

void PinShadow::draw(int width, int height, const std::shared_ptr<const Image>& shape, int opacity) {
    const ShadowStyle style = styleFor(GetDpiForWindow(pin_));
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
                 SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | (IsWindowVisible(pin_) && !isOnAnotherDesktop(pin_) ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

}  // namespace snip::ui
