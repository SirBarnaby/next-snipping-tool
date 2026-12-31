#include "ui/PreviewWindow.h"

#include "win/TryTrace.h"

#include "text/Text.h"
#include "theme/Look.h"
#include "ui/PictureWindow.h"
#include "ui/Sample.h"
#include "win/Bitmap.h"
#include "win/ClickThrough.h"
#include "win/Clock.h"
#include "win/Dpi.h"
#include "win/HiddenWindow.h"
#include "win/OutOfPictures.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <system_error>
#include <utility>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingPreview";
constexpr UINT_PTR TimeUp = 1;
constexpr UINT_PTR LookForPointer = 2;
constexpr UINT LookEvery = 100;  // ms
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
    : events_(std::move(events)),
      options_(options),
      look_(readWindowsLook()),
      eachRedraw_([this] { redrawn(); }),
      sway_([this](bool isSeen) { see(isSeen); }, options.unseen) {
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
    // It has a way of its own to come and go.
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
    if (isLeaving()) {
        stopSliding();
        if (!picture) {  // then this one has none, and nothing of the last one belongs on it
            forgetPicture();
        }
    }
    if (picture) {
        sway_.end();
    }
    // Its time starts again only if there is something new to read or to see.
    const bool isNews = picture || !stay_.isOpen() || card.lines != card_.lines || card.staysOpen != card_.staysOpen;
    if (!isNews && card == card_) {
        return;
    }
    if (sway_.isLeaving()) {
        sway_.end();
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
        standsStill_ = false;
    }
    if (!isAboutTheSame) {  // or what is pressed just now still counts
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
    standsStill_ = standsStill;
    layOut();
    drawAgain();
}

void PreviewWindow::setPicture(std::shared_ptr<const Image> picture) {
    if (!stay_.isOpen()) {
        return;
    }
    const bool isOtherSize = !picture_ || picture->width() != picture_->width() || picture->height() != picture_->height();
    picture_ = std::move(picture);
    faceAtRest_.Reset();
    if (isOtherSize) {
        bitmap_.Reset();
        layOut();
        refresh();
        return;
    }
    const auto same = D2D1::RectU(0, 0, picture_->width(), picture_->height());
    // All pictures of a GIF are alike in whether anything can be seen through them.
    if (bitmap_ && (!isWhole_ || FAILED(bitmap_->CopyFromMemory(&same, picture_->pixels().data(), static_cast<UINT32>(picture_->stride()))))) {
        bitmap_.Reset();
    }
    const RECT place{layout().picture.left, layout().picture.top, layout().picture.right, layout().picture.bottom};
    drawAgain(&place);
}

void PreviewWindow::goAtOnce() {
    stopSliding();
    stay_.close();
    isPointedAt_ = false;  // Windows says no more about the pointer
    stay_.setPointedAt(now(), isHeld_);
    sway_.end();
    refresh();
    forgetPicture();
}

// What was snipped is nobody's business any more, and takes memory.
void PreviewWindow::forgetPicture() {
    picture_.reset();
    bitmap_.Reset();
    faceAtRest_.Reset();
    gifName_.clear();
    standsStill_ = false;
}

void PreviewWindow::hide() {
    if (isLeaving()) {
        return;
    }
    if (!stay_.isVisible() || isComingUp()) {
        goAtOnce();
        return;
    }
    sway_.end();
    press_.reset();
    pressedButton_.reset();
    stay_.close();
    KillTimer(window_, TimeUp);
    // Clicks go through it from here on, since there is nothing left to press.
    letMouseThrough(window_, true);
    const int from = offset();  // after a swipe, or if it was still coming
    go(motion::card::Goes.times(std::max(edge_ - place_.left, from)).startingAt(from));
}

void PreviewWindow::letReturn() {
    if (const int from = stay_.isOpen() ? offset() : 0; from != 0) {
        go(motion::card::SwipeReturns.times(from));
    }
}

void PreviewWindow::go(const motion::Path& offset) {
    way_.emplace().go(offset.onlyIf(look_.animations), snip::now());
    slide();
    if (way_) {
        eachRedraw_.start();
    }
}

void PreviewWindow::redrawn() {
    if (isComingUp()) {
        --redrawsToWait_;
        if (!isComingUp()) {
            comeIn();
        }
    }
    if (way_) {
        slide();
    }
    if (strips_) {
        fadeStrips();
    }
    if (!way_ && !strips_ && !isComingUp()) {
        eachRedraw_.stop();
    }
}

void PreviewWindow::slide() {
    const Time time = snip::now();
    if (way_->isMoving(time)) {
        moveTo(static_cast<int>(std::lround(way_->at(time))));
    } else if (isLeaving()) {
        goAtOnce();
    } else {
        halt();
        moveTo(0);
    }
}

void PreviewWindow::halt() {
    way_.reset();
}

void PreviewWindow::openOrClose() {
    if (hasToBeOpen() == isOpen_) {
        return;
    }
    if (look_.animations && stay_.isVisible()) {
        (strips_ ? *strips_ : strips_.emplace()).go(isOpen_ ? motion::card::StripsGo : motion::card::StripsCome, snip::now());
        eachRedraw_.start();
        isOpen_ = !isOpen_;
    }
    layOut();
    refresh();
}

double PreviewWindow::openness() const {
    return strips_ ? strips_->at(snip::now()) : isOpen_ ? 1 : 0;
}

void PreviewWindow::fadeStrips() {
    if (strips_->isMoving(snip::now())) {
        cut(offset());
        drawAgain();
    } else if (!isLeaving()) {  // or it goes as it looks now
        endFade();
        refresh();
    }
}

void PreviewWindow::endFade() {
    faceAtRest_.Reset();
    if (std::exchange(strips_, std::nullopt) && !isOpen_) {
        layOut();  // and with the strips the room that they had
    }
}

void PreviewWindow::stopSliding() {
    const bool wasLeaving = isLeaving();
    halt();
    if (wasLeaving) {
        ShowWindow(window_, SW_HIDE);  // before the mouse is for it again
        letMouseThrough(window_, false);
        moveTo(0);
    }
}

int PreviewWindow::offset() const {
    return onDesktop({0, 0}).x - place_.left;
}

Point PreviewWindow::onDesktop(Point at) const {
    RECT there{};
    GetWindowRect(window_, &there);
    return {at.x + there.left, at.y + there.top};
}

void PreviewWindow::close() {
    hide();
    events_.closed();
}

void PreviewWindow::setSnipping(bool snipping) {
    if (snipping && isLeaving()) {
        goAtOnce();
    }
    stay_.setSnipping(now(), snipping);
    if (snipping) {
        sway_.end();
    }
    refresh();
}

void PreviewWindow::setAside(bool aside) {
    if (stay_.isAside() == aside) {
        return;
    }
    const bool wasVisible = stay_.isVisible();
    stay_.setAside(now(), aside);
    if (!aside && stay_.isOpen()) {
        stay_.show(now(), std::max(options_.leastStay, windowsStay()), card_.staysOpen);
    }
    if (!aside) {
        sway_.end();
    } else if (look_.animations && wasVisible && !way_ && !isComingUp()) {  // or it was only just on its way in
        sway_.leave(drawn());
    }
    refresh();
}

void PreviewWindow::setAway(bool away) {
    stay_.setAway(now(), away);
    refresh();
}

void PreviewWindow::keepClearOf(const Rect& other) {
    if (std::exchange(keepClearOf_, other) == other || !stay_.isOpen()) {
        return;
    }
    const Rect before = place_;
    const bool wasOpen = isOpen_;
    layOut();
    if (place_ != before || isOpen_ != wasOpen) {  // it hears of each step of that window, and mostly nothing changes here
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
        const PreviewSettings settings{
            .dpi = dpi, .textPercent = look_.textPercent, .likeWindows = likeWindows_, .isOpen = isOpen, .standsStill = standsStill_};
        return layOutPreview(card_, size, settings,
                             [this](std::wstring_view words, int fontSize, int width) { return fonts_.measure(words, fontSize, width); });
    };
    if (hasToBeOpen() != isOpen_) {  // for another reason than openOrClose() knows
        isOpen_ = !isOpen_;
        strips_.reset();
    }
    open_ = layOutAs(true);
    atRest_ = layOutAs(false);
    faceAtRest_.Reset();
    dpi_ = dpi;
    tellNarrator();
    setTips();
    const RECT& work = about.rcWork;
    // Where it has room for everything. It grows upward then, so nothing moves under the pointer.
    place_ = placePreview({work.left, work.top, work.right, work.bottom}, open_.size.width, open_.size.height,
                          look::scaled(look::preview::FromScreenEdge, dpi), keepClearOf_);
    edge_ = work.right;
    place_.top = place_.bottom - layout().size.height;
}

void PreviewWindow::tellNarrator() {
    std::vector<WindowAutomation::Item> items;
    presses_.clear();
    const int down = layout().size.height - open_.size.height;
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
    if (!open_.play.empty()) {
        add(std::wstring(text(Text::Play)), open_.play, [this] { events_.playWanted(); });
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
    for (const PreviewLayout::ButtonPlace& button : layout().buttons) {
        if (button.glyph != 0) {
            tips.push_back({.place = button.place, .words = button.words});
        }
    }
    tips_->setDark((look_.darkWindows || layout().isOnPicture) && !look_.highContrast);
    tips_->set(std::move(tips));
}

void PreviewWindow::refresh() {
    if (stay_.isVisible()) {
        // It goes above everything only as it comes up. Later it would cover a menu that is open over it.
        const bool isHidden = !IsWindowVisible(window_);
        const bool comesUp = isHidden || isComingUp();
        const bool isAway = !comesUp && (way_ || GetCapture() == window_);  // from its place, and stays there for now
        // It can be on another screen from now on, so one that slides is asked how far it has come, and not where it is.
        const int right = !isAway ? 0 : way_ ? static_cast<int>(std::lround(way_->at(snip::now()))) : offset();
        if (comesUp) {
            endFade();
        }
        cut(right);  // if it comes up, all of it has to be drawn
        if (comesUp) {
            SetLayeredWindowAttributes(window_, 0, 0, LWA_ALPHA);
        }
        // Drawn before it shows. Windows may still put its last picture on the screen once more, so nobody sees it
        // until that is over.
        SetWindowPos(window_, HWND_TOPMOST, place_.left + right, place_.top, place_.width(),
                     place_.height(), SWP_NOACTIVATE | SWP_NOREDRAW | (isHidden ? 0U : SWP_NOZORDER));
        drawAgain();
        if (isHidden) {
            ShowWindow(window_, SW_SHOWNOACTIVATE);
        }
        UpdateWindow(window_);
        if (comesUp) {
            halt();
            moveTo(look_.animations ? edge_ - place_.left : 0);
            redrawsToWait_ = UntilSeen;
            eachRedraw_.start();
        }
        sway_.moveTo(place_.moved(offset(), 0));
    } else if (!isLeaving() && !sway_.isLeaving()) {
        halt();
        endFade();
        redrawsToWait_ = 0;
        ShowWindow(window_, SW_HIDE);
    }
    setTimer();
}

void PreviewWindow::comeIn() {
    redrawsToWait_ = 0;
    go(motion::card::Comes.times(edge_ - place_.left));
    SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
}

void PreviewWindow::setTimer() {
    if (const auto left = stay_.left(now())) {
        SetTimer(window_, TimeUp, static_cast<UINT>(std::max<long long>(left->count(), USER_TIMER_MINIMUM)), nullptr);
    } else {
        KillTimer(window_, TimeUp);
    }
}

// Windows doesn't note it down for what is cut off just now, so this does.
void PreviewWindow::drawAgain(const RECT* place) {
    isStale_ = true;
    InvalidateRect(window_, place, FALSE);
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
    isStale_ = shown_ != Rect{0, 0, place_.width(), place_.height()};
    if (sway_.isShown()) {
        sway_.setPicture(drawn().picture);
    }
}

SwayWindow::Card PreviewWindow::drawn() {
    RECT place{};
    GetWindowRect(window_, &place);
    SwayWindow::Card card{
        .picture = {}, .place = {place.left, place.top, place.right, place.bottom}, .dpi = dpi_, .edge = edge_, .window = window_};
    const Bitmap bitmap(card.place.width(), card.place.height());
    const Owned<HDC, DeleteDC> device(CreateCompatibleDC(nullptr));
    HGDIOBJ const before = SelectObject(device.get(), bitmap.handle.get());
    if (before && draw(device.get())) {
        GdiFlush();
        card.picture = Image(static_cast<std::uint32_t>(card.place.width()), static_cast<std::uint32_t>(card.place.height()));
        std::memcpy(card.picture.pixels().data(), bitmap.pixels, card.picture.pixels().size());
    }
    SelectObject(device.get(), before);
    return card;
}

void PreviewWindow::see(bool isSeen) {
    const bool isOver = !stay_.isVisible() && !isLeaving();
    if (isOver) {
        ShowWindow(window_, SW_HIDE);
    }
    // One that nobody could see at all would lose the pointer to whatever is behind it.
    SetLayeredWindowAttributes(window_, 0, isSeen || isOver ? 255 : 1, LWA_ALPHA);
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
            // Around a freeform snip the card shows.
            isWhole_ = picture_->isOpaque();
            bitmap_ = isWhole_ ? toBitmap(*target_.Get(), *picture_) : toBitmap(*target_.Get(), multipliedByAlpha(*picture_));
        }
        target_->BeginDraw();
        const Canvas canvas(*target_.Get(), fonts_);
        ui::paint(canvas, layout(), {.palette = look_.windows, .accent = look_.accent}, bitmap_.Get(), pointed_);
        if (strips_) {
            drawAtRest(static_cast<float>(1 - openness()));
        }
        require(target_->EndDraw(), "EndDraw");
        return true;
    } catch (const std::system_error&) {
        faceAtRest_.Reset();
        bitmap_.Reset();
        target_.Reset();
        return false;
    }
}

// The two are alike but for what lies on the picture, so only that seems to fade.
void PreviewWindow::drawAtRest(float opacity) {
    const auto size = D2D1::SizeF(static_cast<float>(atRest_.size.width), static_cast<float>(atRest_.size.height));
    if (!faceAtRest_) {
        ComPtr<ID2D1BitmapRenderTarget> face;
        require(target_->CreateCompatibleRenderTarget(size, &face), "CreateCompatibleRenderTarget");
        face->BeginDraw();
        ui::paint(Canvas(*face.Get(), fonts_), atRest_, {.palette = look_.windows, .accent = look_.accent}, bitmap_.Get());
        require(face->EndDraw(), "EndDraw");
        require(face->GetBitmap(&faceAtRest_), "GetBitmap");
    }
    const auto top = static_cast<float>(layout().size.height) - size.height;
    target_->DrawBitmap(faceAtRest_.Get(), D2D1::RectF(0, top, size.width, top + size.height), opacity);
}

// What lies beyond the edge of its screen doesn't show, since there can be another one. Nor does the room above that
// only the strips need, as far as they aren't there.
void PreviewWindow::cut(int offset) {
    const Rect whole{0, 0, place_.width(), place_.height()};
    Rect part = whole;
    part.right = std::clamp(edge_ - place_.left - offset, 0, whole.right);
    part.top = static_cast<int>(std::lround((layout().size.height - atRest_.size.height) * (1 - openness())));
    const Rect before = std::exchange(shown_, part);
    if (before == part) {
        return;
    }
    const bool showsMore = before.united(part) != before;
    // Windows would forget over this what still has to be drawn.
    const bool isToBeDrawn = (isStale_ && showsMore) || GetUpdateRect(window_, nullptr, FALSE);
    SetWindowRgn(window_, part == whole ? nullptr : CreateRectRgn(part.left, part.top, part.right, part.bottom), FALSE);
    if (isToBeDrawn) {
        drawAgain();
    }
}

void PreviewWindow::moveTo(int offset) {
    cut(offset);
    SetWindowPos(window_, nullptr, place_.left + offset, place_.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    sway_.moveTo(place_.moved(offset, 0));
}

bool PreviewWindow::hasToBeOpen() const noexcept {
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
    openOrClose();
    return {at.x, at.y + before - place_.top};
}

void PreviewWindow::hold(bool on) {
    isHeld_ = on;
    stay_.setPointedAt(now(), on || isPointedAt_);
    if (stay_.isOpen()) {
        openOrClose();
        setTimer();
    }
}

Rect PreviewWindow::placeOf(Card::Button button) const {
    const auto found = std::ranges::find(open_.buttons, button, &PreviewLayout::ButtonPlace::button);
    return found == open_.buttons.end() ? Rect{} : found->place.moved(place_.left, place_.bottom - open_.size.height);
}

void PreviewWindow::pointerMoved(Point at) {
    at = setPointedAt(true, at);
    KillTimer(window_, TimeUp);
    waitUntilLeft();
    if (isInFrontAt(pointer().at)) {
        SetTimer(window_, LookForPointer, LookEvery, nullptr);
    }
    if (look_.animations) {
        sway_.getReady();
    }

    if (press_) {
        const auto before = press_->kind();
        switch (press_->moveTo(onDesktop(at))) {
            case PreviewPress::Kind::Swipe:
                sway_.letGo();
                moveTo(pressedAt_ + press_->offset());
                break;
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
    const auto button = layout().pressableAt(at);
    // A button that was pressed shows it only while the pointer is still on it.
    const Pointed next{.button = pressedButton_ && button != pressedButton_ ? std::nullopt : button,
                       .pressed = pressedButton_.has_value() && button == pressedButton_};
    if (next.button != pointed_.button || next.pressed != pointed_.pressed) {
        pointed_ = next;
        drawAgain();
    }
}

void PreviewWindow::waitUntilLeft() {
    if (!options_.pointer) {  // or Windows would find that the real one isn't here
        TRACKMOUSEEVENT leave{.cbSize = sizeof leave, .dwFlags = TME_LEAVE, .hwndTrack = window_, .dwHoverTime = 0};
        TrackMouseEvent(&leave);
    }
}

// Windows says so at once when the mouse goes, but not always. After a press it can say it while the mouse rests on
// the card, and then not again when that really goes. Of a finger or a pen it says nothing. So this also looks for
// itself, until the pointer has gone.
void PreviewWindow::pointerGone() {
    const auto [at, isLeftBehind] = pointer();
    const bool isHere = isInFrontAt(at);
    if (isHere) {
        SetTimer(window_, LookForPointer, LookEvery, nullptr);
        if (!isLeftBehind) {
            return;
        }
    } else {
        KillTimer(window_, LookForPointer);
    }
    if (pointed_.button) {
        pointed_ = {};
        drawAgain();
    }
    if (isHere) {
        // Nothing holds the card any more, but its buttons stay for the next tap.
        stay_.setPointedAt(now(), isHeld_);
    } else {
        (void)setPointedAt(false);
    }
    setTimer();
}

PointerPlace PreviewWindow::pointer() const {
    return options_.pointer ? options_.pointer() : findPointer();
}

bool PreviewWindow::isInFrontAt(POINT at) const {
    if (!options_.pointer) {
        return snip::isInFrontAt(window_, at);
    }
    const Point corner = onDesktop({0, 0});
    return stay_.isVisible() && Rect{0, 0, place_.width(), place_.height()}.moved(corner.x, corner.y).contains({at.x, at.y});
}

void PreviewWindow::noteWhereThePointerIs() {
    cameUp_ = now();
    const POINT at = pointer().at;
    pointerThen_ = {at.x, at.y};
}

// Whether a press there can be the second of two that were meant for what was there before.
bool PreviewWindow::wasAlreadyThere(Point at) const {
    if (now() - cameUp_ >= PreviewStay::Time(GetDoubleClickTime())) {
        return false;
    }
    const Point corner = onDesktop({0, 0});
    const Point then{pointerThen_.x - corner.x, pointerThen_.y - corner.y};
    // As far as Windows lets a hand move between two clicks.
    const bool hasHardlyMoved = std::abs(then.x - at.x) <= GetSystemMetricsForDpi(SM_CXDOUBLECLK, dpi_) &&
                                std::abs(then.y - at.y) <= GetSystemMetricsForDpi(SM_CYDOUBLECLK, dpi_);
    const auto button = buttonAt(layout().buttons, at);
    return hasHardlyMoved || (button && button == buttonAt(layout().buttons, then));
}

void PreviewWindow::pointerPressed(Point at) {
    at = setPointedAt(true, at);
    SetCapture(window_);
    if (isComingUp()) {
        comeIn();
    }
    halt();  // what is under the pointer stays there until it is let go
    pressedAt_ = offset();
    isMeant_ = !wasAlreadyThere(at);
    pressedButton_ = layout().pressableAt(at);
    if (!pressedButton_) {
        // Measured on the desktop, because the window follows the pointer.
        press_.emplace(onDesktop(at), GetSystemMetrics(SM_CXDRAG));
        if (look_.animations && isMeant_) {
            sway_.press(drawn(), at);
        }
    }
    pointerMoved(at);
}

void PreviewWindow::pointerReleased(Point at) {
    const auto press = std::exchange(press_, std::nullopt);
    const auto button = std::exchange(pressedButton_, std::nullopt);
    ReleaseCapture();
    pointed_ = {.button = layout().pressableAt(at), .pressed = false};
    drawAgain();

    // Where the second click of two lands is chance: on the Undo that has taken the place of "Stop saving", or on
    // the card itself, which opens the snip.
    if (!isMeant_ && (!press || press->kind() == PreviewPress::Kind::Click)) {
        return;
    }
    if (button) {
        if (button != pointed_.button) {
            return;  // slid off it
        }
        if (button == layout().numberOfClose()) {
            close();
        } else if (button == layout().numberOfPlay()) {
            events_.playWanted();
        } else {
            events_.pressed(layout().buttons[*button].button);
        }
    } else if (press && press->kind() == PreviewPress::Kind::Click) {
        events_.clicked();
    } else if (press && press->kind() == PreviewPress::Kind::Swipe) {
        if (press->isFarEnough(layout().size.width)) {
            close();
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
        case WM_MOUSEMOVE:
            // Windows also says this when only a window has moved, and again and again while one moves. Where a finger
            // or a pen has left the pointer, that would hold the card for good.
            if (isFromTouch(GetMessageExtraInfo()) || !pointer().isLeftBehind) {
                pointerMoved(at);
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: pointerPressed(at); return 0;
        case WM_LBUTTONUP: pointerReleased(at); return 0;
        case WM_RBUTTONUP: {
            const Point there = onDesktop(at);
            events_.menuWanted({there.x, there.y});
            return 0;
        }
        case WM_MOUSELEAVE:
            tryTrace(GetCapture() == window_ ? "card left while it was pressed" : isInFrontAt(pointer().at) ? "card left, but the pointer is there" : "card left");
            if (GetCapture() == window_) {
                return 0;  // not while it is pressed, or the button would be gone before it is let go
            }
            pointerGone();
            return 0;
        case WM_CAPTURECHANGED:
            sway_.letGo();
            letReturn();
            // If another window has taken the pointer, nothing comes of the press.
            press_.reset();
            pressedButton_.reset();
            waitUntilLeft();  // Windows says at once if the pointer isn't here any more
            return 0;
        case WM_TIMER:
            if (wide == LookForPointer) {
                if (GetCapture() != window_) {
                    pointerGone();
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
