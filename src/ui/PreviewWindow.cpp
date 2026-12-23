#include "ui/PreviewWindow.h"

#include "theme/Look.h"
#include "win/Handle.h"
#include "win/OutOfPictures.h"

#include <dwmapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <utility>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPreview";
constexpr UINT_PTR TimeUp = 1;

PreviewStay::Time now() noexcept {
    return PreviewStay::Time(GetTickCount64());
}

bool contains(const Rect& rect, Point at) noexcept {
    return rect.contains(at);
}

// Windows' own "Show notifications for", in the settings under Ease of Access.
PreviewStay::Time windowsStay() noexcept {
    ULONG seconds = 0;
    return SystemParametersInfoW(SPI_GETMESSAGEDURATION, 0, &seconds, 0) ? std::chrono::seconds(seconds)
                                                                       : PreviewStay::Time{};
}

bool hasSameButtons(const Card& a, const Card& b) {
    return std::ranges::equal(a.offers, b.offers, {}, &Card::Offer::button, &Card::Offer::button);
}

}  // namespace

PreviewWindow::PreviewWindow(Events events, const Options& options)
    : events_(std::move(events)), options_(options), look_(readWindowsLook()) {
    WNDCLASSW description{};
    description.style = CS_DBLCLKS;
    description.lpfnWndProc = onMessage;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, WindowClass, L"",
                              WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, description.hInstance, nullptr);
    if (!window_) {
        throwLastError("a window for the preview");
    }
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
    keepOutOfPictures(window_);
    const BOOL yes = TRUE;
    // The picture must be there at once, not fade in.
    DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (options_.unseen) {
        require(DwmSetWindowAttribute(window_, DWMWA_CLOAK, &yes, sizeof yes), "DWMWA_CLOAK");
    }

    ComPtr<ID2D1Factory> factory;
    require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
    const auto format = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
    require(factory->CreateDCRenderTarget(&format, &target_), "CreateDCRenderTarget");
}

PreviewWindow::~PreviewWindow() {
    SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
    DestroyWindow(window_);
}

void PreviewWindow::show(Card card, std::shared_ptr<const Image> picture, const Rect& snipped) {
    if (!stay_.isOpen() || !hasSameButtons(card, card_)) {
        buttonsChanged_ = now();
    }
    card_ = std::move(card);
    if (picture) {
        picture_ = std::move(picture);
        snipped_ = snipped;
        bitmap_.Reset();
    }
    press_.reset();
    pressedButton_.reset();
    stay_.show(now(), std::max(options_.leastStay, windowsStay()), card_.staysOpen);
    layOut();
    refresh();
}

void PreviewWindow::hide() {
    stay_.close();
    refresh();
    // What was snipped is nobody's business any more, and takes memory.
    picture_.reset();
    bitmap_.Reset();
}

void PreviewWindow::close() {
    hide();
    events_.closed();
}

void PreviewWindow::setSnipping(bool snipping) {
    stay_.setSnipping(now(), snipping);
    refresh();
}

void PreviewWindow::setAway(bool away) {
    stay_.setAway(now(), away);
    refresh();
}

void PreviewWindow::setLook(const WindowsLook& look, bool sizeOfWindowsOwn) {
    look_ = look;
    sizeOfWindowsOwn_ = sizeOfWindowsOwn;
    if (stay_.isOpen()) {
        layOut();
        refresh();
    }
}

void PreviewWindow::layOut() {
    const RECT snipped{snipped_.left, snipped_.top, snipped_.right, snipped_.bottom};
    const HMONITOR screen = MonitorFromRect(&snipped, MONITOR_DEFAULTTONEAREST);
    MONITORINFO about{};
    about.cbSize = sizeof about;
    GetMonitorInfoW(screen, &about);
    UINT dpi = 96;
    UINT same = 96;
    GetDpiForMonitor(screen, MDT_EFFECTIVE_DPI, &dpi, &same);

    const Size size = picture_ ? Size{static_cast<int>(picture_->width()), static_cast<int>(picture_->height())} : Size{};
    layout_ = layOutPreview(card_, size, {.dpi = dpi, .textPercent = look_.textPercent, .sizeOfWindowsOwn = sizeOfWindowsOwn_},
                            [this](std::wstring_view words, int fontSize, int width) {
                                return fonts_.measure(words, fontSize, width);
                            });
    const RECT& work = about.rcWork;
    place_ = placePreview({work.left, work.top, work.right, work.bottom}, layout_.size.width, layout_.size.height,
                          look::scaled(look::preview::FromScreenEdge, dpi));
    bitmap_.Reset();
}

void PreviewWindow::refresh() {
    if (stay_.isVisible()) {
        // Drawn before it shows, so nothing old is ever seen.
        SetWindowPos(window_, HWND_TOPMOST, place_.left, place_.top, place_.width(), place_.height(),
                     SWP_NOACTIVATE | SWP_NOREDRAW);
        RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE);
        ShowWindow(window_, SW_SHOWNOACTIVATE);
        UpdateWindow(window_);
    } else {
        ShowWindow(window_, SW_HIDE);
    }
    if (const auto left = stay_.left(now())) {
        SetTimer(window_, TimeUp, static_cast<UINT>(std::max<long long>(left->count(), USER_TIMER_MINIMUM)), nullptr);
    } else {
        KillTimer(window_, TimeUp);
    }
}

void PreviewWindow::paint() {
    PAINTSTRUCT about{};
    HDC device = BeginPaint(window_, &about);
    RECT area{};
    GetClientRect(window_, &area);
    if (SUCCEEDED(target_->BindDC(device, &area))) {
        if (!bitmap_ && picture_) {
            const auto size = D2D1::SizeU(picture_->width(), picture_->height());
            // Seen through parts of a freeform snip show the card behind them.
            const auto kind = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
            if (FAILED(target_->CreateBitmap(size, picture_->pixels().data(), static_cast<UINT32>(picture_->stride()), kind,
                                             &bitmap_))) {
                bitmap_.Reset();
            }
        }
        target_->BeginDraw();
        ui::paint(Canvas(*target_.Get(), fonts_), layout_, {.palette = look_.windows, .accent = look_.accent}, bitmap_.Get(),
                  pointed_);
        if (target_->EndDraw() == D2DERR_RECREATE_TARGET) {
            bitmap_.Reset();
            InvalidateRect(window_, nullptr, FALSE);
        }
    }
    EndPaint(window_, &about);
}

void PreviewWindow::moveTo(int offset) const {
    SetWindowPos(window_, nullptr, place_.left + offset, place_.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

std::optional<std::size_t> PreviewWindow::buttonAt(Point at) const {
    const auto found = std::ranges::find_if(layout_.buttons, [&](const auto& button) { return contains(button.place, at); });
    return found == layout_.buttons.end() ? std::nullopt
                                          : std::optional(static_cast<std::size_t>(found - layout_.buttons.begin()));
}

void PreviewWindow::pointerMoved(Point at) {
    stay_.setPointedAt(now(), true);
    KillTimer(window_, TimeUp);
    TRACKMOUSEEVENT leave{.cbSize = sizeof leave, .dwFlags = TME_LEAVE, .hwndTrack = window_, .dwHoverTime = 0};
    TrackMouseEvent(&leave);

    if (press_) {
        const auto before = press_->kind();
        switch (press_->moveTo({at.x + place_.left, at.y + place_.top})) {
            case PreviewPress::Kind::Swipe: moveTo(press_->offset()); break;
            case PreviewPress::Kind::DragOut:
                if (before == PreviewPress::Kind::Click) {
                    press_.reset();
                    ReleaseCapture();
                    events_.draggedOut();
                }
                break;
            default: break;
        }
        return;
    }
    const auto button = buttonAt(at);
    // A button that was pressed shows it only while the pointer is still on it.
    const Pointed next{.button = pressedButton_ && button != pressedButton_ ? std::nullopt : button,
                       .pressed = pressedButton_.has_value() && button == pressedButton_};
    if (next.button != pointed_.button || next.pressed != pointed_.pressed) {
        pointed_ = next;
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void PreviewWindow::pointerPressed(Point at) {
    SetCapture(window_);
    pressedButton_ = buttonAt(at);
    isOnClose_ = contains(layout_.close, at);
    if (!pressedButton_ && !isOnClose_) {
        // Measured on the desktop, because the window follows the pointer.
        press_.emplace(Point{at.x + place_.left, at.y + place_.top}, GetSystemMetrics(SM_CXDRAG));
    }
    pointerMoved(at);
}

void PreviewWindow::pointerReleased(Point at) {
    const auto press = std::exchange(press_, std::nullopt);
    const auto button = std::exchange(pressedButton_, std::nullopt);
    const bool wasOnClose = std::exchange(isOnClose_, false);
    ReleaseCapture();
    pointed_ = {.button = buttonAt(at), .pressed = false};
    InvalidateRect(window_, nullptr, FALSE);

    if (wasOnClose) {
        if (contains(layout_.close, at)) {
            close();
        }
    } else if (button) {
        // The second click of two on "Stop saving" would hit the Undo that has taken its place.
        const bool isTooSoon = now() - buttonsChanged_ < PreviewStay::Time(GetDoubleClickTime());
        if (button == buttonAt(at) && !isTooSoon) {
            events_.pressed(layout_.buttons[*button].button);
        }
    } else if (press && press->kind() == PreviewPress::Kind::Click) {
        events_.clicked();
    } else if (press && press->kind() == PreviewPress::Kind::Swipe) {
        if (press->isFarEnough(layout_.size.width)) {
            close();
        } else {
            moveTo(0);
        }
    }
}

LRESULT PreviewWindow::handle(UINT message, WPARAM wide, LPARAM data) {
    const Point at{GET_X_LPARAM(data), GET_Y_LPARAM(data)};
    switch (message) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: paint(); return 0;
        case WM_MOUSEMOVE: pointerMoved(at); return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: pointerPressed(at); return 0;
        case WM_LBUTTONUP: pointerReleased(at); return 0;
        case WM_RBUTTONUP: events_.menuWanted({at.x + place_.left, at.y + place_.top}); return 0;
        case WM_MOUSELEAVE:
            pointed_ = {};
            InvalidateRect(window_, nullptr, FALSE);
            stay_.setPointedAt(now(), false);
            refresh();
            return 0;
        case WM_CAPTURECHANGED:
            // Another window has taken the pointer, so nothing comes of the press.
            if (press_) {
                press_.reset();
                moveTo(0);
            }
            pressedButton_.reset();
            return 0;
        case WM_TIMER:
            KillTimer(window_, TimeUp);
            if (const auto left = stay_.left(now()); left && *left == PreviewStay::Time{}) {
                close();
            } else {
                refresh();
            }
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
            // Another resolution, or a taskbar in another place.
            if (stay_.isOpen()) {
                layOut();
                refresh();
            }
            return 0;
        default: return DefWindowProcW(window_, message, wide, data);
    }
}

LRESULT CALLBACK PreviewWindow::onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    auto* const self = reinterpret_cast<PreviewWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(window, message, wide, data);
    }
    try {
        return self->handle(message, wide, data);
    } catch (...) {
        return 0;  // nothing may leave a window procedure
    }
}

}  // namespace snip::ui
