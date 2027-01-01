#include "ui/PinWindow.h"

#include "theme/AccentLine.h"
#include "ui/Sample.h"
#include "win/HiddenWindow.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPin";

std::vector<Rect> screens() {
    std::vector<Rect> found;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR, HDC, LPRECT area, LPARAM data) -> BOOL {
            reinterpret_cast<std::vector<Rect>*>(data)->push_back({area->left, area->top, area->right, area->bottom});
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found;
}

// Windows shows a tool window on every desktop, which others have found and nobody documents. A
// pin has no place in the taskbar either way, because it belongs to a hidden window. SnipJourney tries both.
DWORD styleFor(const PinWindow::Options& options) {
    return WS_EX_TOPMOST | (options.plays ? PlayingFace::Style : StillFace::Style) | (options.onEveryDesktop ? WS_EX_TOOLWINDOW : 0);
}

}  // namespace

PinWindow::PinWindow(PinPainter& painter, Events events, std::shared_ptr<const Image> picture, const Rect& snipped,
                     const WindowsLook& look, const Options& options)
    : painter_(painter),
      events_(std::move(events)),
      picture_(std::move(picture)),
      isWhole_(picture_->isOpaque()),
      plays_(options.plays),
      isUnseen_(options.unseen),
      frame_(options.frame),
      snipped_(snipped),
      shape_(snipped),
      screens_(screens()),
      look_(look),
      owner_(makeHiddenWindow(L"SnippingPinOwner", DefWindowProcW, nullptr, Hears::Broadcasts)) {
    // A window that belongs to a tool window is on every desktop too, whatever its own style.
    SetWindowLongPtrW(owner_.get(), GWL_EXSTYLE, 0);
    WNDCLASSW description{};
    description.style = CS_DBLCLKS;
    description.lpfnWndProc = windowProcOf<PinWindow, &PinWindow::handle>;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
    description.hIcon = LoadIconW(description.hInstance, MAKEINTRESOURCEW(1));  // for Alt+Tab, where a pin is that stays on its desktop
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    window_ = CreateWindowExW(styleFor(options), WindowClass, options.name.c_str(), WS_POPUP, snipped.left,
                              snipped.top, 1, 1, owner_.get(), nullptr, description.hInstance, nullptr);
    if (!window_) {
        throwLastError("a window for a pin");
    }
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    const BOOL yes = TRUE;
    // It is there already, as far as anyone can see, so it doesn't fade in.
    DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (options.unseen) {
        require(DwmSetWindowAttribute(window_, DWMWA_CLOAK, &yes, sizeof yes), "DWMWA_CLOAK");
    }
    try {
        if (options.plays) {
            face_ = std::make_unique<PlayingFace>(painter, window_);
        } else {
            face_ = std::make_unique<StillFace>(painter, window_);
        }
        face_->setPicture(picture_);
        draw();
    } catch (...) {
        SetWindowLongPtrW(window_, GWLP_USERDATA, 0);  // the window lives on for a moment, and this doesn't
        throw;
    }
    ShowWindow(window_, SW_SHOWNOACTIVATE);  // whoever pins goes on with what they were doing
}

PinWindow::~PinWindow() {
    stopHearing();
}

void PinWindow::setPicture(std::shared_ptr<const Image> picture) {
    const bool isOtherSize = picture->width() != picture_->width() || picture->height() != picture_->height();
    picture_ = std::move(picture);
    face_->setPicture(picture_);
    if (isOtherSize || !plays_) {
        isWhole_ = picture_->isOpaque();
        shape_.resize(static_cast<int>(picture_->width()), static_cast<int>(picture_->height()));
        shape_.keepOn(screens());  // smaller now, all of it could lie beyond the edge
        draw();
    }
}

void PinWindow::setLook(const WindowsLook& look) {
    const WindowsLook before = std::exchange(look_, look);
    if (before.accent != look.accent || before.highContrast != look.highContrast) {
        draw();
    }
}

void PinWindow::setFrame(const PinFrame& frame) {
    if (std::exchange(frame_, frame) != frame) {
        draw();
    }
}

void PinWindow::setOnEveryDesktop(bool onEveryDesktop) {
    const LONG_PTR before = GetWindowLongPtrW(window_, GWL_EXSTYLE);
    const LONG_PTR style = onEveryDesktop ? before | WS_EX_TOOLWINDOW : before & ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);
    if (style != before) {
        // Windows only looks at this when a window appears.
        ShowWindow(window_, SW_HIDE);
        SetWindowLongPtrW(window_, GWL_EXSTYLE, style);
        ShowWindow(window_, SW_SHOWNOACTIVATE);
    }
}

void PinWindow::bringForward() {
    shape_.fadeBy(100);  // as solid as it can be
    shape_.keepOn(screens());
    draw();
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void PinWindow::toRealSize() {
    const Rect area = shape_.area();
    shape_.toRealSize({(area.left + area.right) / 2, (area.top + area.bottom) / 2});
    shape_.keepOn(screens());
    draw();
}

void PinWindow::stopHearing() noexcept {
    SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
}

PinWindow::Seen PinWindow::seen() const {
    const Rect area = shape_.area();
    const Size size{area.width(), area.height()};
    auto picture = picture_;
    constexpr std::int64_t MostToDraw = 2'000'000;  // pixels, about 30 ms
    const bool isQuick = std::int64_t{size.width} * size.height <= MostToDraw;
    if (!plays_ && isQuick && size != Size{picture_->whole().width(), picture_->whole().height()}) {
        // As it was drawn. The graphics chip makes a slightly different picture of it at this size, which is still
        // better than a large one that stands there for a while after it was closed.
        picture = std::make_shared<const Image>(drawImage(size, painter_.fonts(), [&](const Canvas& canvas, ID2D1RenderTarget& target) {
            const auto bitmap = isWhole_ ? toBitmap(target, *picture_) : toBitmap(target, multipliedByAlpha(*picture_));
            paintPin(canvas, target, bitmap.Get(), size, 0, {});
        }));
    } else if (!isWhole_) {
        picture = std::make_shared<const Image>(multipliedByAlpha(*picture_));
    }
    return {.place = area,
            .picture = std::move(picture),
            .shadow = shadow_ ? shadow_->picture() : Image{},
            .edge = edge(),
            .color = borderColor(),
            .aroundIt = shadow_ ? shadow_->margin() : 0,
            .opacity = shape_.opacity() / 100.0,
            .isSolid = isWhole_ && shape_.opacity() == 100};
}

int PinWindow::edge() const {
    // Without a shadow, as in high contrast, a line is all that tells it from what lies behind it.
    const int border = look_.highContrast ? std::max(1, frame_.border) : frame_.border;
    return isWhole_ ? look::scaled(border, GetDpiForWindow(window_)) : 0;
}

look::Color PinWindow::borderColor() const noexcept {
    // In high contrast only the colors that are chosen in Windows
    return look_.highContrast ? look_.windows.text : frame_.isAccent ? look_.accent : look::pin::GrayBorder;
}

void PinWindow::draw() {
    isDrawn_ = true;
    face_->draw(shape_, edge(), borderColor());
    drawShadow();
}

void PinWindow::drawShadow() {
    constexpr std::int64_t MostPixels = 9'000'000;  // a 4K screen has a little less, and around more nobody sees it
    const Rect area = shape_.area();
    const int width = area.width() + 2 * edge();
    const int height = area.height() + 2 * edge();
    // Windows gives none in high contrast.
    if (!frame_.hasShadow || look_.highContrast || std::int64_t{width} * height > MostPixels) {
        shadow_.reset();
        return;
    }
    try {
        if (!shadow_) {
            shadow_ = std::make_unique<PinShadow>(window_, isUnseen_);
        }
        shadow_->draw(width, height, isWhole_ ? nullptr : picture_, shape_.opacity());
    } catch (const std::exception&) {
        shadow_.reset();  // too little memory. The pin itself matters more
    }
}

void PinWindow::placeWindow() const {
    const Rect area = shape_.area();
    SetWindowPos(window_, nullptr, area.left - edge(), area.top - edge(), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void PinWindow::scroll(int delta, bool fades, Point at) {
    // Touchpads and fine wheels send less than a whole step at a time.
    scrolled_ += delta;
    const int steps = scrolled_ / WHEEL_DELTA;
    scrolled_ -= steps * WHEEL_DELTA;
    if (steps != 0 && fades) {
        shape_.fadeBy(steps);
        face_->fade(shape_);
        if (shadow_) {
            shadow_->fade(shape_.opacity());
        }
    } else if (steps != 0) {
        const Rect before = shape_.area();
        shape_.zoomBy(steps, at);
        shape_.keepOn(screens());
        isDrawn_ = isDrawn_ && shape_.area() == before;
    }
    // A quick turn of the wheel is drawn once, where it ends.
    MSG more;
    if (!isDrawn_ && !PeekMessageW(&more, window_, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_NOREMOVE)) {
        draw();
    }
}

// For those who don't use the mouse. The menu key and Shift+F10 come as WM_CONTEXTMENU.
bool PinWindow::press(WPARAM key) {
    const bool isCtrl = GetKeyState(VK_CONTROL) < 0;
    const int step = GetKeyState(VK_SHIFT) < 0 ? 10 : 1;
    const auto move = [&](int right, int down) {
        shape_.moveBy(right * step, down * step);
        shape_.keepOn(screens());
        placeWindow();
        return true;
    };
    const Rect area = shape_.area();
    const Point middle{(area.left + area.right) / 2, (area.top + area.bottom) / 2};
    switch (key) {
        case VK_ESCAPE: events_.closed(); return true;
        case VK_SPACE: events_.clicked(); return true;
        case VK_LEFT: return move(-1, 0);
        case VK_RIGHT: return move(1, 0);
        case VK_UP: return move(0, -1);
        case VK_DOWN: return move(0, 1);
        case VK_ADD:
        case VK_OEM_PLUS: scroll(WHEEL_DELTA, isCtrl, middle); return true;
        case VK_SUBTRACT:
        case VK_OEM_MINUS: scroll(-WHEEL_DELTA, isCtrl, middle); return true;
        case VK_NUMPAD0: key = '0'; break;
        default: break;
    }
    return isCtrl && key <= 0xFF && events_.keyWithCtrl(static_cast<std::uint8_t>(key), GetKeyState(VK_SHIFT) < 0);
}

LRESULT PinWindow::handle(UINT message, WPARAM wide, LPARAM data) {
    const Rect area = shape_.area();
    const auto onDesktop = [this](LPARAM place) {
        POINT at{GET_X_LPARAM(place), GET_Y_LPARAM(place)};
        ClientToScreen(window_, &at);
        return Point{at.x, at.y};
    };
    constexpr std::array<UINT, 4> Uses{WM_LBUTTONDOWN, WM_MOUSEWHEEL, WM_KEYDOWN, WM_CONTEXTMENU};
    if (std::ranges::find(Uses, message) != Uses.end()) {
        events_.used();
    }
    switch (message) {
        case WM_SETFOCUS:
            if (look_.animations) {
                chip_ = painter_.chip();
            }
            return 0;
        case WM_KILLFOCUS: chip_.reset(); return 0;  // it may stay for days
        case WM_LBUTTONDOWN:
            SetFocus(window_);
            SetCapture(window_);
            held_ = onDesktop(data);
            return 0;
        case WM_MOUSEMOVE:
            if (held_) {
                const Point at = onDesktop(data);
                // A hand is never quite still, and a click is no move.
                if (!dragged_ && (std::abs(at.x - held_->x) >= GetSystemMetrics(SM_CXDRAG) ||
                                  std::abs(at.y - held_->y) >= GetSystemMetrics(SM_CYDRAG))) {
                    dragged_ = Point{held_->x - area.left, held_->y - area.top};
                }
                if (dragged_) {
                    shape_.moveTo({at.x - dragged_->x, at.y - dragged_->y});
                    shape_.keepOn(screens());
                    placeWindow();
                }
            }
            return 0;
        case WM_LBUTTONUP: {
            const bool isClick = held_ && !dragged_;
            ReleaseCapture();
            if (isClick) {
                events_.clicked();
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            held_.reset();
            dragged_.reset();
            return 0;
        case WM_LBUTTONDBLCLK: events_.closed(); return 0;
        case WM_MOUSEWHEEL:
            scroll(GET_WHEEL_DELTA_WPARAM(wide), (GET_KEYSTATE_WPARAM(wide) & MK_CONTROL) != 0,
                   {GET_X_LPARAM(data), GET_Y_LPARAM(data)});
            return 0;
        case WM_KEYDOWN: return press(wide) ? 0 : DefWindowProcW(window_, message, wide, data);
        case WM_CONTEXTMENU: {
            // From the keyboard it has no place, so the menu opens on the pin.
            const bool isKey = data == -1;
            events_.menuWanted(isKey ? POINT{(area.left + area.right) / 2, (area.top + area.bottom) / 2}
                                     : POINT{GET_X_LPARAM(data), GET_Y_LPARAM(data)});
            return 0;
        }
        case WM_CLOSE: events_.closed(); return 0;
        case WM_WINDOWPOSCHANGED:
            if (shadow_) {
                shadow_->follow();
            }
            return DefWindowProcW(window_, message, wide, data);
        case WM_PAINT:
            ValidateRect(window_, nullptr);
            face_->repair();
            return 0;
        case WM_DISPLAYCHANGE:
            // The screen that it was on may be gone.
            if (auto now = screens(); !now.empty()) {
                shape_.follow(screens_, now);
                shape_.keepOn(now);
                screens_ = std::move(now);
            }
            draw();  // the graphics chip may be another one now
            return 0;
        case WM_DPICHANGED: draw(); return 0;  // the picture keeps its size, only the line around it changes
        default: return DefWindowProcW(window_, message, wide, data);
    }
}

}  // namespace snip::ui
