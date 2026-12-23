#include "ui/PinWindow.h"

#include "theme/AccentLine.h"
#include "ui/Sample.h"
#include "win/HiddenWindow.h"

#include <d2d1_1.h>
#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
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
// pin has no place in the taskbar either way, because it belongs to a hidden window. Both are
// still to be tried on the real screen.
DWORD styleFor(bool onEveryDesktop) {
    return WS_EX_LAYERED | WS_EX_TOPMOST | (onEveryDesktop ? WS_EX_TOOLWINDOW : 0);
}

}  // namespace

void paintPin(const Canvas& canvas, ID2D1RenderTarget& target, ID2D1Bitmap* picture, Size size, int edge, look::Color accent) {
    const Rect inside{edge, edge, edge + size.width, edge + size.height};
    canvas.clear({0, 0, 0, 0});
    const D2D1_RECT_F place{static_cast<float>(inside.left), static_cast<float>(inside.top),
                            static_cast<float>(inside.right), static_cast<float>(inside.bottom)};
    // Words in a smaller picture stay readable only this way.
    ComPtr<ID2D1DeviceContext> context;
    if (size.width < static_cast<int>(picture->GetPixelSize().width) &&
        SUCCEEDED(target.QueryInterface(IID_PPV_ARGS(&context)))) {
        context->DrawBitmap(picture, &place, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    } else {
        canvas.picture(inside, picture);
    }
    if (edge > 0) {
        const auto outline = look::doubleOutlineAround(inside, edge / 3);
        for (std::size_t side = 0; side < outline.line.size(); ++side) {
            canvas.fill(outline.inner[side], look::DoubleOutline::InnerColor);
            canvas.fill(outline.line[side], accent);
            canvas.fill(outline.outer[side], look::DoubleOutline::OuterColor);
        }
    }
}

ID2D1DCRenderTarget& PinPainter::target() {
    if (!target_) {
        ComPtr<ID2D1Factory1> factory;
        require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
        const auto format = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        require(factory->CreateDCRenderTarget(&format, &target_), "CreateDCRenderTarget");
    }
    return *target_.Get();
}

void PinPainter::makeAgain() noexcept {
    target_.Reset();
    ++round_;
}

PinWindow::PinWindow(PinPainter& painter, Events events, std::shared_ptr<const Image> picture, const Rect& snipped,
                     const WindowsLook& look, const Options& options)
    : events_(std::move(events)),
      picture_(std::move(picture)),
      isWhole_(picture_->isOpaque()),
      snipped_(snipped),
      shape_(snipped),
      look_(look),
      painter_(painter),
      owner_(makeHiddenWindow(L"SnippingPinOwner", DefWindowProcW, nullptr, Hears::Broadcasts)) {
    WNDCLASSW description{};
    description.style = CS_DBLCLKS;
    description.lpfnWndProc = windowProcOf<PinWindow, &PinWindow::handle>;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    window_ = CreateWindowExW(styleFor(options.onEveryDesktop), WindowClass, options.name.c_str(), WS_POPUP, snipped.left,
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
        draw();
    } catch (...) {
        SetWindowLongPtrW(window_, GWLP_USERDATA, 0);  // the window lives on for a moment, and this doesn't
        throw;
    }
    ShowWindow(window_, SW_SHOWNOACTIVATE);  // whoever pins goes on with what they were doing
}

PinWindow::~PinWindow() {
    SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
}

void PinWindow::setPicture(std::shared_ptr<const Image> picture) {
    picture_ = std::move(picture);
    isWhole_ = picture_->isOpaque();
    bitmap_.Reset();
    shape_.resize(static_cast<int>(picture_->width()), static_cast<int>(picture_->height()));
    shape_.keepOn(screens());  // smaller now, all of it could lie beyond the edge
    draw();
}

void PinWindow::setLook(const WindowsLook& look) {
    if (std::exchange(look_, look).accent != look.accent) {
        draw();
    }
}

void PinWindow::setOnEveryDesktop(bool onEveryDesktop) {
    const auto style = static_cast<LONG_PTR>(styleFor(onEveryDesktop));
    if (style != (GetWindowLongPtrW(window_, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW))) {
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

int PinWindow::edge() const {
    return isWhole_ ? 3 * look::scaled(look::LineWidth, GetDpiForWindow(window_)) : 0;
}

void PinWindow::draw() {
    isDrawn_ = true;
    const Rect area = shape_.area();
    const int edge = this->edge();
    SIZE size{area.width() + 2 * edge, area.height() + 2 * edge};
    BITMAPINFO about{};
    about.bmiHeader = {sizeof(BITMAPINFOHEADER), size.cx, -size.cy, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* pixels = nullptr;
    const Owned<HBITMAP, DeleteObject> bitmap(CreateDIBSection(nullptr, &about, DIB_RGB_COLORS, &pixels, nullptr, 0));
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(nullptr));
    if (!bitmap || !memory) {
        throwLastError("memory for a pin");
    }
    const HGDIOBJ before = SelectObject(memory.get(), bitmap.get());
    const auto paint = [&] {
        bringPicture();
        ID2D1DCRenderTarget& target = painter_.target();
        const RECT whole{0, 0, size.cx, size.cy};
        require(target.BindDC(memory.get(), &whole), "BindDC");
        target.BeginDraw();
        paintPin(Canvas(target, painter_.fonts()), target, bitmap_.Get(), {area.width(), area.height()}, edge, look_.accent);
        require(target.EndDraw(), "EndDraw");
    };
    try {
        paint();
    } catch (const std::system_error&) {
        painter_.makeAgain();  // the graphics chip was reset meanwhile, which any of the steps can notice
        paint();
    }
    GdiFlush();
    POINT place{area.left - edge, area.top - edge};
    POINT start{};
    BLENDFUNCTION blend = this->blend();
    const BOOL worked = UpdateLayeredWindow(window_, nullptr, &place, &size, memory.get(), &start, 0, &blend, ULW_ALPHA);
    SelectObject(memory.get(), before);
    if (!worked) {
        throwLastError("UpdateLayeredWindow");
    }
}

void PinWindow::bringPicture() {
    if (!bitmap_ || bitmapRound_ != painter_.round()) {
        bitmap_ = toBitmap(painter_.target(), isWhole_ ? *picture_ : multipliedByAlpha(*picture_));
        bitmapRound_ = painter_.round();
    }
}

BLENDFUNCTION PinWindow::blend() const {
    return {AC_SRC_OVER, 0, static_cast<BYTE>(shape_.opacity() * 255 / 100), AC_SRC_ALPHA};
}

void PinWindow::placeWindow() const {
    const Rect area = shape_.area();
    SetWindowPos(window_, nullptr, area.left - edge(), area.top - edge(), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// The picture stays as Windows has it.
void PinWindow::applyOpacity() const {
    BLENDFUNCTION blend = this->blend();
    UpdateLayeredWindow(window_, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &blend, ULW_ALPHA);
}

void PinWindow::scroll(int delta, bool fades, Point at) {
    // Touchpads and fine wheels send less than a whole step at a time.
    scrolled_ += delta;
    const int steps = scrolled_ / WHEEL_DELTA;
    scrolled_ -= steps * WHEEL_DELTA;
    if (steps == 0) {
        return;
    }
    if (fades) {
        shape_.fadeBy(steps);
        applyOpacity();
        return;
    }
    const Rect before = shape_.area();
    shape_.zoomBy(steps, at);
    shape_.keepOn(screens());
    isDrawn_ = isDrawn_ && shape_.area() == before;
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
        case VK_LEFT: return move(-1, 0);
        case VK_RIGHT: return move(1, 0);
        case VK_UP: return move(0, -1);
        case VK_DOWN: return move(0, 1);
        case VK_ADD:
        case VK_OEM_PLUS: scroll(WHEEL_DELTA, isCtrl, middle); return true;
        case VK_SUBTRACT:
        case VK_OEM_MINUS: scroll(-WHEEL_DELTA, isCtrl, middle); return true;
        case 'C':
            if (isCtrl) {
                events_.copyWanted();
            }
            return isCtrl;
        default: return false;
    }
}

LRESULT PinWindow::handle(UINT message, WPARAM wide, LPARAM data) {
    const Rect area = shape_.area();
    switch (message) {
        case WM_LBUTTONDOWN: {
            POINT at{GET_X_LPARAM(data), GET_Y_LPARAM(data)};
            ClientToScreen(window_, &at);
            SetFocus(window_);
            SetCapture(window_);
            dragged_ = Point{at.x - area.left, at.y - area.top};
            return 0;
        }
        case WM_MOUSEMOVE:
            if (dragged_) {
                POINT at{GET_X_LPARAM(data), GET_Y_LPARAM(data)};
                ClientToScreen(window_, &at);
                shape_.moveTo({at.x - dragged_->x, at.y - dragged_->y});
                shape_.keepOn(screens());
                placeWindow();
            }
            return 0;
        case WM_LBUTTONUP: ReleaseCapture(); return 0;
        case WM_CAPTURECHANGED: dragged_.reset(); return 0;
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
        case WM_DISPLAYCHANGE:
            // The screen that it was on may be gone.
            shape_.keepOn(screens());
            placeWindow();
            return 0;
        case WM_DPICHANGED: draw(); return 0;  // the picture keeps its size, only the line around it changes
        default: return DefWindowProcW(window_, message, wide, data);
    }
}

}  // namespace snip::ui
