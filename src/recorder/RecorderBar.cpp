#include "recorder/RecorderBar.h"

#include "capture/Screen.h"
#include "recorder/BarPaint.h"
#include "recorder/DecimalPoint.h"
#include "recorder/ForbiddenWindows.h"
#include "recorder/LineLayout.h"
#include "text/Text.h"
#include "win/Handle.h"
#include "win/OutOfPictures.h"

#include <dwmapi.h>
#include <ole2.h>
#include <uiautomation.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <string_view>
#include <utility>

namespace snip::recorder {
namespace {

constexpr UINT_PTR WakeTimer = 1;

// From Narrator. The first value is the place of the button among what Narrator knows.
constexpr UINT PressMessage = WM_APP;

// Looking through all windows on the desktop takes a while, so it isn't done with every number that
// changes. A little less than a second, because no timer is exact.
constexpr auto BetweenChecks = std::chrono::milliseconds{900};

RECT toWindows(const Rect& rect) { return {rect.left, rect.top, rect.right, rect.bottom}; }

// A window without a frame, above all others, that never gets the keyboard and is on no list of
// windows. Hidden at first.
HWND makeFloating(const wchar_t* name, WNDPROC procedure, const Rect& place, void* self) {
    WNDCLASSEXW description{};
    description.cbSize = sizeof description;
    description.lpfnWndProc = procedure;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = name;
    // Fails if it is there already, which is fine.
    RegisterClassExW(&description);
    const HWND window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, name,
                                        L"", WS_POPUP, place.left, place.top, place.width(), place.height(),
                                        nullptr, nullptr, description.hInstance, nullptr);
    if (!window) {
        throwLastError("a window of the recorder");
    }
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
    const BOOL still = TRUE;
    DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &still, sizeof still);
    return window;
}

void destroy(HWND window) {
    if (window) {
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        DestroyWindow(window);
    }
}

Point pointIn(LPARAM where) { return {GET_X_LPARAM(where), GET_Y_LPARAM(where)}; }

// Puts windows somewhere in one go, so that none is seen there before the others. If Windows can't,
// they stay, and the next time puts it right.
class PlaceTogether {
public:
    explicit PlaceTogether(std::size_t most) : all_(BeginDeferWindowPos(static_cast<int>(most))) {}
    ~PlaceTogether() {
        if (all_) {
            EndDeferWindowPos(all_);
        }
    }
    PlaceTogether(const PlaceTogether&) = delete;
    PlaceTogether& operator=(const PlaceTogether&) = delete;

    void add(HWND window, const Rect& rect) {
        if (all_) {
            all_ = DeferWindowPos(all_, window, nullptr, rect.left, rect.top, rect.width(), rect.height(),
                                  SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
        }
    }

private:
    HDWP all_;
};

// Of a message that comes with a place in the window.
Point onDesktop(HWND window, LPARAM where) {
    POINT point{GET_X_LPARAM(where), GET_Y_LPARAM(where)};
    ClientToScreen(window, &point);
    return {point.x, point.y};
}

void tellWhenPointerLeaves(HWND window) {
    TRACKMOUSEEVENT leave{.cbSize = sizeof leave, .dwFlags = TME_LEAVE, .hwndTrack = window};
    TrackMouseEvent(&leave);
}

class Painting {
public:
    explicit Painting(HWND window) : window_(window), dc_(BeginPaint(window, &details_)) {}
    ~Painting() { EndPaint(window_, &details_); }
    Painting(const Painting&) = delete;
    Painting& operator=(const Painting&) = delete;

    [[nodiscard]] HDC dc() const noexcept { return dc_; }

private:
    HWND window_;
    PAINTSTRUCT details_{};
    HDC dc_;
};

// When the message that is being handled was made. The clock of messages is only good to about
// 16 ms, but a busy thread can be far behind.
Time messageTime() {
    const DWORD late = GetTickCount() - static_cast<DWORD>(GetMessageTime());
    constexpr DWORD Longest = 10'000;  // more than that is no message from now
    return now() - std::chrono::milliseconds(late < Longest ? late : 0);
}

}  // namespace

struct RecorderBar::LineWindow {
    LineWindow(LineSide side, RecorderBar& bar) : layout(std::move(side)), owner(bar), place(layout.window) {
        window = makeFloating(L"SnipRecordingLine", procedure, place, this);
        try {
            keepOutOfPictures(window);
        } catch (...) {
            destroy(window);
            throw;
        }
    }
    ~LineWindow() { destroy(window); }
    LineWindow(const LineWindow&) = delete;
    LineWindow& operator=(const LineWindow&) = delete;

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM first, LPARAM second) noexcept {
        auto* const self = reinterpret_cast<LineWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self && self->window) {
            try {
                return self->handle(message, first, second);
            } catch (const std::exception&) {
                return 0;  // as with the bar
            }
        }
        return DefWindowProcW(window, message, first, second);
    }

    LRESULT handle(UINT message, WPARAM first, LPARAM second) {
        switch (message) {
            case WM_PAINT: {
                const Painting painting(window);
                for (const LineSide::Strip& strip : layout.strips) {
                    const RECT where = toWindows(strip.place);
                    SetDCBrushColor(painting.dc(), RGB(strip.color.red, strip.color.green, strip.color.blue));
                    FillRect(painting.dc(), &where, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                }
                return 0;
            }
            case WM_MOUSEACTIVATE:
                return MA_NOACTIVATE;
            case WM_SETCURSOR:
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return TRUE;
            case WM_MOUSEMOVE:
            case WM_MOUSELEAVE:
                hasPointer = message == WM_MOUSEMOVE;
                if (hasPointer) {
                    tellWhenPointerLeaves(window);
                }
                owner.tellPlace();
                return 0;
            case WM_LBUTTONDOWN:
                owner.beginDrag(true, onDesktop(window, second));
                return 0;
            default:
                return DefWindowProcW(window, message, first, second);
        }
    }

    LineSide layout;
    RecorderBar& owner;
    Rect place;  // where the window is, until it is put where the layout wants it
    bool hasPointer = false;
    HWND window = nullptr;
};

RecorderBar::RecorderBar(const Place& where, Options options, ui::Fonts& fonts, std::function<Facts()> facts,
                         Actions actions)
    : place_(where),
      options_(std::move(options)),
      fonts_(fonts),
      facts_(std::move(facts)),
      actions_(std::make_shared<const Actions>(std::move(actions))),
      side_(BarSide::Below),
      control_(where.area == where.screen, options_.updatesPerSecond, now()) {
    require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()), "D2D1CreateFactory");
    bar_ = makeFloating(L"SnipRecordingBar", procedure, {0, 0, 1, 1}, this);
    try {
        keepOutOfPictures(bar_);
        automation_ = std::make_unique<ui::WindowAutomation>(bar_, PressMessage, std::wstring(text(Text::RecordingControls)));
        tips_.emplace(bar_);
        changeLook(look_);
    } catch (...) {
        letGo();
        throw;
    }
}

RecorderBar::~RecorderBar() { letGo(); }

// First of all the window forgets this, because Narrator can still ask it while the rest goes.
void RecorderBar::letGo() noexcept {
    SetWindowLongPtrW(bar_, GWLP_USERDATA, 0);
    automation_.reset();
    tips_.reset();
    destroy(bar_);
}

void RecorderBar::show() {
    isShown_ = true;
    for (const auto& side : line_) {
        ShowWindow(side->window, SW_SHOWNOACTIVATE);
    }
    ShowWindow(bar_, SW_SHOWNOACTIVATE);
    automation_->say(text(Text::RecordingStarted));
    checkEverything();
}

void RecorderBar::readLookAgain() {
    if (const WindowsLook look = readWindowsLook(); look != look_) {
        changeLook(look);
    }
}

// The taskbar was moved, or shows and hides by itself.
void RecorderBar::readWorkAreaAgain() {
    MONITORINFO screen{.cbSize = sizeof screen};
    const RECT area = toWindows(place_.area);
    if (GetMonitorInfoW(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &screen)) {
        const Rect workArea = capture::toRect(screen.rcWork);
        if (workArea != place_.workArea) {
            place_.workArea = workArea;
            changeLook(look_);
        }
    }
}

void RecorderBar::changeLook(const WindowsLook& look) {
    look_ = look;
    chooseSide();
    line_.clear();  // drawn anew
    layOutLineAnew();
    tips_->setDark(look_.darkApps && !look_.highContrast);
    target_.Reset();
    InvalidateRect(bar_, nullptr, FALSE);
    refresh();
}

// For the bar at its tallest, so that a message never moves it to another side. Nor does it go to one
// while the area is dragged, because it may be what the pointer holds.
void RecorderBar::chooseSide() {
    const auto tallest = [this] { return layOut({.cannotRecordWindow = true}).size.height; };
    if (!drag_) {
        side_ = BarSide::Below;  // above it is as wide
        side_ = sideOfBar(place_.area, tallest(), place_.workArea, place_.dpi);
        if (side_ != BarSide::Inside) {
            corner_.reset();
        }
    }
    tallest_ = tallest();
    growsUp_ = wouldGrowUp();
}

ui::MeasureWords RecorderBar::measure() const {
    return [this](std::wstring_view words, int size, int width) { return fonts_.measure(words, size, width); };
}

BarLayout RecorderBar::layOut(const BarFacts& facts) const {
    return layOutBar(facts,
                     {.dpi = place_.dpi,
                      .textPercent = look_.textPercent,
                      .decimalPoint = decimalPoint(),
                      .growsUp = growsUp_,
                      .width = widthOfBar(side_, place_.area, place_.workArea, place_.dpi)},
                     measure());
}

// Where the area reaches the edge of the screen there is no line, so it can have fewer sides than before.
void RecorderBar::layOutLineAnew() {
    std::vector<LineSide> sides = layOutLine(place_.area, place_.screen, place_.dpi, look_.accent);
    line_.resize(std::min(line_.size(), sides.size()));
    for (std::size_t i = 0; i < sides.size(); ++i) {
        if (i < line_.size()) {
            if (line_[i]->layout.strips != sides[i].strips) {
                InvalidateRect(line_[i]->window, nullptr, FALSE);
            }
            line_[i]->layout = std::move(sides[i]);
        } else {
            line_.push_back(std::make_unique<LineWindow>(std::move(sides[i]), *this));
            if (isShown_) {
                ShowWindow(line_.back()->window, SW_SHOWNOACTIVATE);
            }
        }
    }
}

// The bar and the line, wherever they aren't where they should be.
void RecorderBar::putInPlace() {
    PlaceTogether together(line_.size() + 1);
    for (const auto& side : line_) {
        if (side->place != side->layout.window) {
            side->place = side->layout.window;
            together.add(side->window, side->place);
        }
    }
    if (const Rect wanted = placeNow(); wanted != barPlace_) {
        barPlace_ = wanted;
        together.add(bar_, barPlace_);
    }
}

void RecorderBar::update() { checkEverything(); }

// Once a second, and whenever something happens to the bar.
void RecorderBar::checkEverything() {
    if (WaitForSingleObject(lookWatch_.changed(), 0) == WAIT_OBJECT_0) {
        lookWatch_.listenAgain();
        readLookAgain();
    }
    nextCheck_ = now() + BetweenChecks;
    if (!facts_().paused) {
        const bool cannot = hasForbiddenWindow(place_.area);
        if (cannot && !control_.cannotRecordWindow()) {
            automation_->say(text(Text::CannotRecordWindow));
        }
        control_.sayCannotRecordWindow(cannot, now());
    }
    refresh();
}

// Draws only if something in the bar is different.
void RecorderBar::refresh() {
    const Facts facts = facts_();
    if (facts.paused != wasPaused_) {
        wasPaused_ = facts.paused;
        facts.paused ? control_.pause() : control_.resume();
        automation_->say(text(facts.paused ? Text::Paused : Text::RecordingResumed));
    }
    BarLayout next = layOut({.length = facts.length,
                             .bytes = facts.bytes,
                             .frames = facts.frames,
                             .framesPerSecond = facts.framesPerSecond,
                             .area = {place_.area.width(), place_.area.height()},
                             .paused = facts.paused,
                             .cannotRecordWindow = control_.cannotRecordWindow()});
    const bool resized = next.size.width != layout_.size.width || next.size.height != layout_.size.height;
    const bool renamed = !std::ranges::equal(next.facts, layout_.facts, {}, &BarLayout::Fact::name, &BarLayout::Fact::name);
    const bool differs = resized || renamed || next.timeWords != layout_.timeWords ||
                         !std::ranges::equal(next.facts, layout_.facts, {}, &BarLayout::Fact::words, &BarLayout::Fact::words);
    layout_ = std::move(next);
    putInPlace();
    if (resized || renamed) {
        updateTooltips();
    }
    if (differs) {
        InvalidateRect(bar_, nullptr, FALSE);
        updateAutomation();
    }
    setCloaked(!control_.isVisible(now()));
    schedule();
    tellPlace();
}

Rect RecorderBar::placeNow() const {
    return corner_ ? placeBarAt(*corner_, layout_, place_.workArea)
                   : placeBar(side_, place_.area, layout_.size, place_.workArea, place_.dpi);
}

// A message goes where there is room for it, so that the buttons stay.
bool RecorderBar::wouldGrowUp() const {
    return corner_ ? corner_->y + tallest_ > place_.workArea.bottom : side_ != BarSide::Below;
}

void RecorderBar::tellPlace() {
    const Rect seen = isCloaked_ ? Rect{} : barPlace_;
    if (std::exchange(toldPlace_, seen) != seen && actions_->moved) {
        actions_->moved(seen);
    }
    const bool isOnLine = std::ranges::any_of(line_, [](const auto& side) { return side->hasPointer; });
    const Rect pointer = drag_ || isOnLine ? place_.screen : seen;
    if (std::exchange(toldPointer_, pointer) != pointer && actions_->usesPointer) {
        actions_->usesPointer(pointer);
    }
}

void RecorderBar::schedule() {
    const Time time = now();
    const std::optional<Time> wake = isShown_ ? control_.nextWake(time, facts_().length) : std::nullopt;
    if (wake) {
        const auto wait = std::chrono::ceil<std::chrono::milliseconds>(*wake - time).count();
        SetTimer(bar_, WakeTimer, static_cast<UINT>(std::max<long long>(wait, 1)), nullptr);
    } else {
        KillTimer(bar_, WakeTimer);
    }
}

// Not with SW_HIDE, after which some windows leave a black area in pictures.
void RecorderBar::setCloaked(bool cloaked) {
    if (cloaked != isCloaked_) {
        isCloaked_ = cloaked;
        const BOOL value = cloaked ? TRUE : FALSE;
        DwmSetWindowAttribute(bar_, DWMWA_CLOAK, &value, sizeof value);
    }
}

void RecorderBar::updateTooltips() {
    const auto wordsOf = [](Text words, const std::wstring& shortcut = {}) {
        return shortcut.empty() ? std::wstring(text(words)) : text(Text::TooltipWithShortcut, {text(words), shortcut});
    };
    std::vector<ui::Tips::Tip> tips{{layout_.buttons[0].place, wordsOf(wasPaused_ ? Text::Resume : Text::Pause)},
                              {layout_.buttons[1].place, wordsOf(Text::Stop, options_.stopShortcut)},
                              {layout_.buttons[2].place, wordsOf(Text::Cancel)}};
    for (const BarLayout::Fact& fact : layout_.facts) {
        tips.push_back({fact.place, fact.name});
    }
    tips_->set(std::move(tips));
}

void RecorderBar::updateAutomation() {
    std::vector<ui::WindowAutomation::Item> items{
        {.name = std::wstring(text(Text::RecordingTime)), .value = layout_.timeWords, .place = layout_.time}};
    for (const BarLayout::Fact& fact : layout_.facts) {
        // That it is paused says the name already.
        items.push_back({.name = fact.name, .value = fact.isQuiet ? fact.words : L"", .place = fact.place});
    }
    const std::array names = {wasPaused_ ? Text::ResumeRecording : Text::PauseRecording, Text::StopRecording,
                              Text::CancelRecording};
    for (std::size_t i = 0; i < names.size(); ++i) {
        items.push_back({.name = std::wstring(text(names[i])), .isButton = true, .place = layout_.buttons[i].place});
    }
    if (!layout_.message.empty()) {
        items.push_back({.name = layout_.messageWords, .place = layout_.message});
    }
    automation_->update(std::move(items));
}

void RecorderBar::draw() {
    const Painting painting(bar_);
    if (!target_) {
        const auto properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        require(factory_->CreateDCRenderTarget(&properties, &target_), "CreateDCRenderTarget");
    }
    const RECT whole{0, 0, layout_.size.width, layout_.size.height};
    require(target_->BindDC(painting.dc(), &whole), "BindDC");
    target_->BeginDraw();
    paint(ui::Canvas(*target_.Get(), fonts_), layout_, {look_.apps, look_.accent}, pointed_);
    if (target_->EndDraw() == D2DERR_RECREATE_TARGET) {
        target_.Reset();
        InvalidateRect(bar_, nullptr, FALSE);
    }
}

std::optional<std::size_t> RecorderBar::buttonAt(LPARAM where) const {
    const Point point = pointIn(where);
    const auto found = std::ranges::find_if(
        layout_.buttons, [&](const BarLayout::ButtonPlace& button) { return button.place.contains(point); });
    return found == layout_.buttons.end() ? std::nullopt
                                          : std::optional(static_cast<std::size_t>(found - layout_.buttons.begin()));
}

void RecorderBar::setPointed(std::optional<std::size_t> button) {
    if (pointed_.button != button) {
        pointed_.button = button;
        InvalidateRect(bar_, nullptr, FALSE);
    }
}

// Everything but the buttons, while there is something that can go somewhere.
bool RecorderBar::isHandle(Point pointer) const {
    return barPlace_.contains(pointer) &&
           std::ranges::none_of(layout_.buttons, [&](const BarLayout::ButtonPlace& button) {
               return button.place.moved(barPlace_.left, barPlace_.top).contains(pointer);
           });
}

// The bar listens to the pointer, wherever it took hold, because it stays and the line may not.
void RecorderBar::beginDrag(bool movesArea, Point pointer) {
    SetCapture(bar_);
    drag_ = {.movesArea = movesArea,
             .start = pointer,
             .area = place_.area,
             .corner = rowCorner(layout_, barPlace_),
             .pointer = pointer};
    tellPlace();
}

void RecorderBar::dragTo(Point pointer) {
    drag_->pointer = pointer;
    const Point by{pointer.x - drag_->start.x, pointer.y - drag_->start.y};
    // A hand that trembles in a click moves nothing.
    if (!drag_->isMoving && std::abs(by.x) < GetSystemMetrics(SM_CXDRAG) && std::abs(by.y) < GetSystemMetrics(SM_CYDRAG)) {
        return;
    }
    drag_->isMoving = true;
    if (!drag_->movesArea) {
        const Point wanted{drag_->corner.x + by.x, drag_->corner.y + by.y};
        corner_ = rowCorner(layout_, placeBarAt(wanted, layout_, place_.workArea));  // as far as the screen goes
        putInPlace();
        tellPlace();
        return;
    }
    const Place next = actions_->moveArea(drag_->area.moved(by.x, by.y), pointer);
    if (next.area == place_.area) {
        return;
    }
    if (corner_) {  // the bar lies in the area and goes with it
        corner_ = Point{corner_->x + next.area.left - place_.area.left, corner_->y + next.area.top - place_.area.top};
    }
    const bool isOtherScaling = next.dpi != place_.dpi;
    place_ = next;
    if (isOtherScaling) {
        changeLook(look_);
    } else {
        layOutLineAnew();
        refresh();
    }
}

void RecorderBar::endDrag() {
    if (const auto drag = std::exchange(drag_, std::nullopt)) {
        if (drag->movesArea) {
            chooseSide();
        } else if (layout_.message.empty()) {  // or it would change sides under the eyes of whoever reads it
            growsUp_ = wouldGrowUp();
        }
        drag->movesArea ? checkEverything() : refresh();
        control_.point(barPlace_.contains(drag->pointer), now());
        schedule();
    }
}

LRESULT RecorderBar::handle(UINT message, WPARAM first, LPARAM second) {
    if (!tips_) {
        return DefWindowProcW(bar_, message, first, second);  // it is only just being made
    }
    switch (message) {
        case WM_PAINT:
            draw();
            return 0;
        case WM_GETOBJECT:
            return static_cast<LONG>(second) == UiaRootObjectId ? automation_->answer(first, second)
                                                                : DefWindowProcW(bar_, message, first, second);
        case PressMessage:
            if (const std::size_t button = first - 1 - layout_.facts.size(); button < layout_.buttons.size()) {
                const auto actions = actions_;
                actions->press(layout_.buttons[button].button, messageTime());
            }
            return 0;  // the bar may be gone
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_SETCURSOR: {
            POINT pointer{};
            GetCursorPos(&pointer);
            const bool isOnHandle = isHandle({pointer.x, pointer.y});
            SetCursor(LoadCursorW(nullptr, isOnHandle ? IDC_SIZEALL : IDC_ARROW));
            return TRUE;
        }
        case WM_TIMER:
            if (first == WakeTimer) {
                now() < nextCheck_ ? refresh() : checkEverything();
            }
            return 0;
        case WM_SETTINGCHANGE:
            if (first == SPI_SETWORKAREA) {
                readWorkAreaAgain();
            }
            readLookAgain();
            return 0;
        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            readLookAgain();
            return 0;
        case WM_MOUSEMOVE: {
            tellWhenPointerLeaves(bar_);
            control_.point(true, now());
            if (drag_) {
                dragTo(onDesktop(bar_, second));
                return 0;
            }
            // While a button is held down, no other one reacts.
            const auto under = buttonAt(second);
            setPointed(pointed_.pressed && under != pointed_.button ? pointed_.button : under);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (GetCapture() == bar_) {
                return 0;  // not while a button is pressed, or nothing would come of it
            }
            control_.point(false, now());
            setPointed(std::nullopt);
            refresh();
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            pressedAt_ = messageTime();
            setPointed(buttonAt(second));
            pointed_.pressed = pointed_.button.has_value();
            if (pointed_.pressed) {
                SetCapture(bar_);
            } else {
                beginDrag(side_ != BarSide::Inside, onDesktop(bar_, second));
            }
            InvalidateRect(bar_, nullptr, FALSE);
            return 0;
        case WM_CAPTURECHANGED:
            pointed_.pressed = false;
            endDrag();
            InvalidateRect(bar_, nullptr, FALSE);
            tellWhenPointerLeaves(bar_);  // which it says at once if the pointer isn't here any more
            return 0;
        case WM_DPICHANGED:
            // Also comes when the bar is first put on a screen of another scaling, which it knows.
            if (const unsigned dpi = LOWORD(first); dpi != place_.dpi) {
                place_.dpi = dpi;
                changeLook(look_);
            }
            return 0;
        case WM_LBUTTONUP:
            release(second);
            return 0;  // the bar may be gone
        default:
            return DefWindowProcW(bar_, message, first, second);
    }
}

void RecorderBar::release(LPARAM where) {
    const std::optional<std::size_t> pressed = pointed_.pressed ? pointed_.button : std::nullopt;
    const Time when = pressedAt_;
    endDrag();
    ReleaseCapture();
    if (pressed && buttonAt(where) == pressed) {
        const auto actions = actions_;  // stays, whatever becomes of the bar in there
        actions->press(layout_.buttons[*pressed].button, when);
    }
}

LRESULT CALLBACK RecorderBar::procedure(HWND window, UINT message, WPARAM first, LPARAM second) noexcept {
    auto* const self = reinterpret_cast<RecorderBar*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self) {
        try {
            return self->handle(message, first, second);
        } catch (const std::exception&) {
            // A bar that couldn't be drawn or measured is no reason to end a recording. The next
            // second tries again.
            return 0;
        }
    }
    return DefWindowProcW(window, message, first, second);
}

}  // namespace snip::recorder
