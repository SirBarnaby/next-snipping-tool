#include "ui/PreviewWindow.h"

#include "win/TryTrace.h"
#include "text/Text.h"
#include "theme/Look.h"
#include "win/Dpi.h"
#include "win/HiddenWindow.h"
#include "win/OutOfPictures.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdlib>
#include <system_error>
#include <utility>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPreview";
constexpr UINT_PTR TimeUp = 1;
constexpr UINT_PTR Slide = 2;
constexpr UINT PressMessage = WM_APP;  // a button, by Narrator

PreviewStay::Time now() noexcept {
    return PreviewStay::Time(GetTickCount64());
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
    description.lpfnWndProc = windowProcOf<PreviewWindow, &PreviewWindow::handle>;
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
    automation_ = std::make_unique<WindowAutomation>(window_, PressMessage, std::wstring(text(Text::PreviewWindow)));
    if (!options_.unseen) {
        tips_.emplace(window_);
    }
}

PreviewWindow::~PreviewWindow() {
    SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
    automation_.reset();
    tips_.reset();
    DestroyWindow(window_);
}

void PreviewWindow::show(Card card, std::shared_ptr<const Image> picture, const Rect& snipped) {
    endSliding();
    // Its time starts again only if there is something new to read or to see.
    const bool isNews = picture || !stay_.isOpen() || card.lines != card_.lines || card.staysOpen != card_.staysOpen;
    if (!isNews && card == card_) {
        return;
    }
    const bool isAboutTheSame = stay_.isOpen() && !picture && hasSameButtons(card, card_);
    // Not if it comes back after it has stepped aside. Whoever closes the editor with the keyboard still has
    // the pointer on Edit, and means it.
    if (!stay_.isOpen() || !hasSameButtons(card, card_)) {
        noteWhereThePointerIs();
    }
    card_ = std::move(card);
    if (picture) {
        picture_ = std::move(picture);
        snipped_ = snipped;
        bitmap_.Reset();
        gifName_.clear();
        play_ = {};
    }
    if (!isAboutTheSame) {  // or what is pressed just now still counts
        tryTrace("card is about something else, was pressed", pressedButton_.has_value());
        press_.reset();
        pressedButton_.reset();
    }
    if (isNews) {
        stay_.show(now(), std::max(options_.leastStay, windowsStay()), card_.staysOpen);
    }
    layOut();
    refresh();
    // It never takes the focus, so it says by itself what is new on it.
    std::wstring words;
    for (const std::wstring& line : card_.lines) {
        words += (words.empty() ? L"" : L" ") + line;
    }
    if (isNews && !words.empty()) {
        automation_->say(words);
    }
}

void PreviewWindow::setGif(std::wstring name, bool standsStill) {
    gifName_ = std::move(name);
    play_ = standsStill ? placeOfPlay(layout_, dpi_) : Rect{};
    tellNarrator();
    InvalidateRect(window_, nullptr, FALSE);
}

void PreviewWindow::setPicture(std::shared_ptr<const Image> picture) {
    if (!stay_.isOpen()) {
        return;
    }
    const bool isOtherSize = !picture_ || picture->width() != picture_->width() || picture->height() != picture_->height();
    picture_ = std::move(picture);
    if (isOtherSize) {
        bitmap_.Reset();
        layOut();
        refresh();
        return;
    }
    const auto same = D2D1::RectU(0, 0, picture_->width(), picture_->height());
    if (bitmap_ && FAILED(bitmap_->CopyFromMemory(&same, picture_->pixels().data(), static_cast<UINT32>(picture_->stride())))) {
        bitmap_.Reset();
    }
    const RECT place{layout_.picture.left, layout_.picture.top, layout_.picture.right, layout_.picture.bottom};
    InvalidateRect(window_, &place, FALSE);
}

void PreviewWindow::goAtOnce() {
    endSliding();
    stay_.close();
    isPointedAt_ = false;  // Windows says no more about the pointer
    stay_.setPointedAt(now(), isHeld_);
    refresh();
    // What was snipped is nobody's business any more, and takes memory.
    picture_.reset();
    bitmap_.Reset();
}

void PreviewWindow::hide() {
    if (slidesSince_) {
        return;
    }
    if (!look_.animations || !stay_.isVisible()) {
        goAtOnce();
        return;
    }
    RECT there{};
    GetWindowRect(window_, &there);
    stay_.close();
    KillTimer(window_, TimeUp);
    slidesFrom_ = there.left - place_.left;
    slidesSince_ = now();
    // Clicks go through it from here on, since there is nothing left to press.
    SetWindowLongPtrW(window_, GWL_EXSTYLE, GetWindowLongPtrW(window_, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
    SetTimer(window_, Slide, USER_TIMER_MINIMUM, nullptr);
}

void PreviewWindow::slideAway() {
    if (const auto step = previewLeaving(*slidesSince_, now(), layout_.size.width)) {
        SetLayeredWindowAttributes(window_, 0, step->opacity, LWA_ALPHA);
        moveTo(slidesFrom_ + step->offset);
    } else {
        goAtOnce();
    }
}

void PreviewWindow::endSliding() {
    if (std::exchange(slidesSince_, std::nullopt)) {
        KillTimer(window_, Slide);
        ShowWindow(window_, SW_HIDE);  // before it is solid again
        SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
        SetWindowLongPtrW(window_, GWL_EXSTYLE, GetWindowLongPtrW(window_, GWL_EXSTYLE) & ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT));
    }
}

void PreviewWindow::close() {
    hide();
    events_.closed();
}

void PreviewWindow::setSnipping(bool snipping) {
    if (snipping && slidesSince_) {
        goAtOnce();
    }
    stay_.setSnipping(now(), snipping);
    refresh();
}

void PreviewWindow::setAside(bool aside) {
    if (stay_.isAside() == aside) {
        return;
    }
    tryTrace("card aside, was visible", aside, stay_.isVisible());
    stay_.setAside(now(), aside);
    if (!aside && stay_.isOpen()) {
        stay_.show(now(), std::max(options_.leastStay, windowsStay()), card_.staysOpen);
    }
    refresh();
}

void PreviewWindow::setAway(bool away) {
    stay_.setAway(now(), away);
    refresh();
}

void PreviewWindow::keepClearOf(const Rect& other) {
    if (std::exchange(keepClearOf_, other) != other && stay_.isOpen()) {
        layOut();
        refresh();
    }
}

void PreviewWindow::setLook(const WindowsLook& look, bool likeWindows) {
    if (look == look_ && likeWindows == likeWindows_) {
        return;
    }
    look_ = look;
    likeWindows_ = likeWindows;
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
    const unsigned dpi = dpiOf(screen);

    const Size size = picture_ ? Size{static_cast<int>(picture_->width()), static_cast<int>(picture_->height())} : Size{};
    const auto layOutAs = [&](bool isOpen) {
        return layOutPreview(card_, size, {.dpi = dpi, .textPercent = look_.textPercent, .likeWindows = likeWindows_, .isOpen = isOpen},
                             [this](std::wstring_view words, int fontSize, int width) { return fonts_.measure(words, fontSize, width); });
    };
    open_ = layOutAs(true);
    layout_ = isOpen() ? open_ : layOutAs(false);
    dpi_ = dpi;
    if (!play_.empty()) {
        play_ = placeOfPlay(layout_, dpi);
    }
    tellNarrator();
    setTips();
    const RECT& work = about.rcWork;
    // Where it has room for everything. It grows upward then, so nothing moves under the pointer.
    place_ = placePreview({work.left, work.top, work.right, work.bottom}, open_.size.width, open_.size.height,
                          look::scaled(look::preview::FromScreenEdge, dpi), keepClearOf_);
    place_.top = place_.bottom - layout_.size.height;
}

void PreviewWindow::tellNarrator() {
    std::vector<WindowAutomation::Item> items;
    presses_.clear();
    const int down = layout_.size.height - open_.size.height;
    const auto add = [&](const std::wstring& name, const Rect& place, std::function<void()> press = {}) {
        items.push_back({.name = name, .value = {}, .isButton = static_cast<bool>(press), .place = place.moved(0, down)});
        presses_.push_back(std::move(press));
    };
    for (const PreviewLayout::Words& line : open_.lines) {
        add(line.words, line.place);
    }
    if (!gifName_.empty()) {
        add(gifName_, open_.picture);
    }
    if (!play_.empty()) {
        add(std::wstring(text(Text::Play)), play_.moved(0, -down), [this] { events_.playWanted(); });
    }
    for (const PreviewLayout::ButtonPlace& button : open_.buttons) {
        add(button.words, button.place, [this, which = button.button] { events_.pressed(which); });
    }
    add(std::wstring(text(Text::Close)), open_.close, [this] { close(); });
    automation_->update(std::move(items));
}

void PreviewWindow::setTips() {
    if (!tips_) {
        return;
    }
    std::vector<Tips::Tip> tips;
    for (const PreviewLayout::ButtonPlace& button : layout_.buttons) {
        if (button.glyph != 0) {
            tips.push_back({.place = button.place, .words = button.words});
        }
    }
    tips_->setDark((look_.darkWindows || layout_.isOnPicture) && !look_.highContrast);
    tips_->set(std::move(tips));
}

void PreviewWindow::refresh() {
    if (stay_.isVisible()) {
        // It goes above everything only as it comes up. Later it would cover a menu that is open over it.
        const bool comesUp = !IsWindowVisible(window_);
        // Drawn before it shows, so nothing old is ever seen.
        SetWindowPos(window_, HWND_TOPMOST, place_.left, place_.top, place_.width(), place_.height(),
                     SWP_NOACTIVATE | SWP_NOREDRAW | (comesUp ? 0U : SWP_NOZORDER));
        RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE);
        if (comesUp) {
            ShowWindow(window_, SW_SHOWNOACTIVATE);
        }
        UpdateWindow(window_);
    } else if (!slidesSince_) {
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
    // A second time with everything made afresh. More often would help nobody, and the next card or
    // the next thing that happens to this one tries again.
    if (!draw(device)) {
        (void)draw(device);
    }
    EndPaint(window_, &about);
}

bool PreviewWindow::draw(HDC device) {
    RECT area{};
    GetClientRect(window_, &area);
    try {
        if (!target_) {
            // Without the graphics chip, which is no quicker for so small a picture (measured). So
            // there is nothing that could get lost when it is reset or the screens change.
            ComPtr<ID2D1Factory> factory;
            require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
            const auto format = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
            require(factory->CreateDCRenderTarget(&format, &target_), "CreateDCRenderTarget");
        }
        require(target_->BindDC(device, &area), "BindDC");
        if (!bitmap_ && picture_) {
            const auto size = D2D1::SizeU(picture_->width(), picture_->height());
            // Seen through parts of a freeform snip show the card behind them.
            const auto kind = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
            require(target_->CreateBitmap(size, picture_->pixels().data(), static_cast<UINT32>(picture_->stride()), kind, &bitmap_),
                    "CreateBitmap");
        }
        target_->BeginDraw();
        const Canvas canvas(*target_.Get(), fonts_);
        ui::paint(canvas, layout_, {.palette = look_.windows, .accent = look_.accent}, bitmap_.Get(), pointed_);
        if (!play_.empty()) {
            canvas.fill(play_, look::preview::BehindPlay);
            canvas.icon(play_, look::icon::Play, look::scaled(look::preview::PlayIcon, dpi_), look::rgb(0xFFFFFF));
        }
        require(target_->EndDraw(), "EndDraw");
        return true;
    } catch (const std::system_error&) {
        bitmap_.Reset();
        target_.Reset();
        return false;
    }
}

void PreviewWindow::moveTo(int offset) const {
    SetWindowPos(window_, nullptr, place_.left + offset, place_.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

bool PreviewWindow::isOpen() const noexcept {
    BOOL isReaderThere = FALSE;  // Narrator, which can't point at anything
    SystemParametersInfoW(SPI_GETSCREENREADER, 0, &isReaderThere, 0);
    return likeWindows_ || isPointedAt_ || isHeld_ || card_.showsButtons || isForItsButtons(card_) || isReaderThere;
}

Point PreviewWindow::setPointedAt(bool on, Point at) {
    stay_.setPointedAt(now(), on || isHeld_);
    if (std::exchange(isPointedAt_, on) == on || !stay_.isOpen()) {
        return at;
    }
    const int before = place_.top;
    const bool wasOpen = !layout_.close.empty();
    if (wasOpen != isOpen()) {
        layOut();
        refresh();
    }
    return {at.x, at.y + before - place_.top};
}

void PreviewWindow::hold(bool on) {
    isHeld_ = on;
    stay_.setPointedAt(now(), on || isPointedAt_);
    if (stay_.isOpen()) {
        layOut();
        refresh();
    }
}

Rect PreviewWindow::placeOf(Card::Button button) const {
    const auto found = std::ranges::find(open_.buttons, button, &PreviewLayout::ButtonPlace::button);
    return found == open_.buttons.end() ? Rect{} : found->place.moved(place_.left, place_.bottom - open_.size.height);
}

void PreviewWindow::pointerMoved(Point at) {
    at = setPointedAt(true, at);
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
    const auto button = buttonAt(layout_.buttons, at);
    // A button that was pressed shows it only while the pointer is still on it.
    const Pointed next{.button = pressedButton_ && button != pressedButton_ ? std::nullopt : button,
                       .pressed = pressedButton_.has_value() && button == pressedButton_};
    if (next.button != pointed_.button || next.pressed != pointed_.pressed) {
        pointed_ = next;
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void PreviewWindow::noteWhereThePointerIs() {
    tryTrace("card notes the pointer: was open", stay_.isOpen());
    cameUp_ = now();
    POINT at{};
    if (options_.pointer) {
        pointerThen_ = options_.pointer();
    } else if (GetCursorPos(&at)) {
        pointerThen_ = {at.x, at.y};
    }
}

// Whether a press there can be the second of two that were meant for what was there before.
bool PreviewWindow::wasAlreadyThere(Point at) const {
    if (now() - cameUp_ >= PreviewStay::Time(GetDoubleClickTime())) {
        return false;
    }
    const Point then{pointerThen_.x - place_.left, pointerThen_.y - place_.top};
    // As far as Windows lets a hand move between two clicks.
    const bool hasHardlyMoved = std::abs(then.x - at.x) <= GetSystemMetricsForDpi(SM_CXDOUBLECLK, dpi_) &&
                                std::abs(then.y - at.y) <= GetSystemMetricsForDpi(SM_CYDOUBLECLK, dpi_);
    const auto button = buttonAt(layout_.buttons, at);
    return hasHardlyMoved || (button && button == buttonAt(layout_.buttons, then));
}

void PreviewWindow::pointerPressed(Point at) {
    at = setPointedAt(true, at);
    SetCapture(window_);
    isMeant_ = !wasAlreadyThere(at);
    pressedButton_ = buttonAt(layout_.buttons, at);
    isOnClose_ = layout_.close.contains(at);
    tryTrace("card pressed: meant, button", isMeant_, pressedButton_ ? 1 : -1);
    isOnPlay_ = play_.contains(at);
    if (!pressedButton_ && !isOnClose_ && !isOnPlay_) {
        // Measured on the desktop, because the window follows the pointer.
        press_.emplace(Point{at.x + place_.left, at.y + place_.top}, GetSystemMetrics(SM_CXDRAG));
    }
    pointerMoved(at);
}

void PreviewWindow::pointerReleased(Point at) {
    const auto press = std::exchange(press_, std::nullopt);
    const auto button = std::exchange(pressedButton_, std::nullopt);
    const bool wasOnClose = std::exchange(isOnClose_, false);
    const bool wasOnPlay = std::exchange(isOnPlay_, false);
    ReleaseCapture();
    pointed_ = {.button = buttonAt(layout_.buttons, at), .pressed = false};
    InvalidateRect(window_, nullptr, FALSE);

    // Where the second click of two lands is chance: on the Undo that has taken the place of "Stop saving", or on
    // the card itself, which opens the snip.
    if (!isMeant_ && (!press || press->kind() == PreviewPress::Kind::Click)) {
        return;
    }
    if (wasOnClose) {
        if (layout_.close.contains(at)) {
            close();
        }
    } else if (wasOnPlay) {
        if (play_.contains(at)) {
            events_.playWanted();
        }
    } else if (button) {
        if (button == buttonAt(layout_.buttons, at)) {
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
        case WM_GETOBJECT: return automation_ ? automation_->answer(wide, data) : 0;
        case PressMessage:
            if (stay_.isOpen() && wide < presses_.size()) {
                if (const auto press = presses_[wide]) {  // a copy, since it may change what there is to press
                    press();
                }
            }
            return 0;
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
            (void)setPointedAt(false);
            refresh();
            return 0;
        case WM_CAPTURECHANGED:
            tryTrace("card capture changed", pressedButton_.has_value());
            // Another window has taken the pointer, so nothing comes of the press.
            if (press_) {
                press_.reset();
                moveTo(0);
            }
            pressedButton_.reset();
            return 0;
        case WM_TIMER:
            if (wide == Slide) {
                if (slidesSince_) {
                    slideAway();
                }
                return 0;
            }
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

}  // namespace snip::ui
