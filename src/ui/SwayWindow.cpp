#include "ui/SwayWindow.h"

#include "theme/Look.h"
#include "win/Clock.h"
#include "win/OutOfPictures.h"

#include <dwmapi.h>

#include <chrono>
#include <system_error>
#include <utility>

namespace snip::ui {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingSway";
constexpr int Room = 12;  // around the card at 100%. The corner that comes nearest needs 8, and its soft edge 1.
constexpr int UntilSeen = 2;  // redraws until what was shown is on the screen for certain
constexpr std::chrono::milliseconds LongestWait{100};  // for the graphics chip, by whoever has pressed already

LRESULT CALLBACK handle(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    return message == WM_NCHITTEST ? HTTRANSPARENT : DefWindowProcW(window, message, wide, data);
}

HWND makeWindow(const Rect& place, bool unseen) {
    WNDCLASSW description{};
    description.lpfnWndProc = handle;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    HWND const window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, WindowClass, L"", WS_POPUP,
                                        place.left, place.top, place.width(), place.height(), nullptr, nullptr, description.hInstance, nullptr);
    if (!window) {
        throwLastError("a window for the pressed card");
    }
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    if (unseen) {
        DwmSetWindowAttribute(window, DWMWA_CLOAK, &yes, sizeof yes);
    }
    return window;
}

Rect around(const Rect& place, int room) noexcept {
    return {place.left - room, place.top - room, place.right + room, place.bottom + room};
}

}  // namespace

SwayWindow::Shown::Shown(const graphics::Device& device, const Card& card, bool unseen)
    : place(card.place),
      room(look::scaled(Room, card.dpi)),
      distance(look::scaled(static_cast<int>(motion::card::SeenFrom), card.dpi)),
      window(makeWindow(around(card.place, room), unseen)),
      all(device, window.get()) {
    if (!unseen) {
        markOutOfPictures(window.get());
    }
    all.add(turned);
    all.add(picture, turned);
    all.setSmooth(picture, true);
}

SwayWindow::SwayWindow(ShowCard showCard, bool unseen)
    : showCard_(std::move(showCard)), isUnseen_(unseen), eachRedraw_([this] { redrawn(); }) {}

SwayWindow::~SwayWindow() = default;

void SwayWindow::getReady() {
    if (!device_ && !coming_.valid()) {
        coming_ = std::async(std::launch::async, [] { return graphics::createDevice(); });
    }
}

template <typename Work>
bool SwayWindow::tryTo(Work work) {
    try {
        work();
        return true;
    } catch (const std::system_error&) {  // the chip was reset, or there is none
        end();
        return false;
    }
}

bool SwayWindow::comeUp(const Card& card) {
    if (shown_) {
        if (stage_ == Stage::Under) {
            enter(Stage::Over);
        }
        return true;
    }
    getReady();
    return tryTo([&] {
        if (!device_) {
            if (coming_.wait_for(LongestWait) != std::future_status::ready) {
                throw std::system_error(std::make_error_code(std::errc::timed_out));
            }
            device_ = coming_.get();
        }
        enter(Stage::Over);
        shown_.emplace(*device_, card, isUnseen_);
        draw(card.picture);
        shown_->all.show();
        ShowWindow(shown_->window.get(), SW_SHOWNOACTIVATE);
        eachRedraw_.start();
    });
}

void SwayWindow::draw(const Image& picture) {
    graphics::Composition::Layer& layer = shown_->picture;
    const Rect whole = picture.whole();
    if (whole.width() != layer.width || whole.height() != layer.height) {
        shown_->all.makeRoom(layer, whole.width(), whole.height(), true);
    }
    shown_->all.draw(layer, picture, whole);
    shown_->all.put(layer, {shown_->room, shown_->room});
}

void SwayWindow::go(const CardMotion& motion) {
    tryTo([&] {
        const int room = shown_->room;
        shown_->all.turn(shown_->turned, motion, {room, room, room + shown_->place.width(), room + shown_->place.height()}, shown_->distance);
        shown_->all.show();
        eachRedraw_.start();
    });
}

void SwayWindow::enter(Stage stage) noexcept {
    stage_ = stage;
    redraws_ = 0;
}

void SwayWindow::press(const Card& card, Point at) {
    if (isLeaving() || !comeUp(card)) {
        return;
    }
    isHeld_ = true;
    go(sway_.press(at, card.place.width(), card.place.height(), now()));
}

void SwayWindow::letGo() {
    if (shown_ && std::exchange(isHeld_, false)) {
        go(sway_.letGo(now()));
    }
}

void SwayWindow::leave(const Card& card) {
    if (isLeaving() || !comeUp(card)) {
        return;
    }
    isHeld_ = false;
    isLeaving_ = true;
    // Otherwise the card would look out from behind it, so it waits until that is gone.
    if (stage_ == Stage::Alone) {
        showCard_(false);
        go(sway_.leave(now()));
    }
}

void SwayWindow::end() {
    if (shown_ && stage_ == Stage::Alone) {
        showCard_(true);
    }
    goAway();
    device_.reset();
}

void SwayWindow::goAway() {
    eachRedraw_.stop();
    shown_.reset();
    sway_ = {};
    isHeld_ = false;
    isLeaving_ = false;
}

void SwayWindow::setPicture(const Image& picture) {
    if (shown_) {
        tryTo([&] {
            draw(picture);
            shown_->all.show();
        });
    }
}

void SwayWindow::moveTo(const Rect& place) {
    if (shown_ && shown_->place != place) {
        shown_->place = place;
        const Rect all = around(place, shown_->room);
        SetWindowPos(shown_->window.get(), nullptr, all.left, all.top, all.width(), all.height(), SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void SwayWindow::redrawn() {
    ++redraws_;
    switch (stage_) {
        case Stage::Over:
            if (redraws_ >= UntilSeen) {
                enter(Stage::Alone);
                showCard_(false);
                if (isLeaving_) {
                    go(sway_.leave(now()));
                }
            }
            return;
        case Stage::Alone:
            if (shown_->all.isLost()) {
                end();  // nobody would see either of the two
            } else if (sway_.left(now()) > motion::Since{}) {
                return;
            } else if (isLeaving_) {
                goAway();
                device_.reset();
            } else if (isHeld_) {
                eachRedraw_.stop();  // nothing moves until it is let go
            } else {
                enter(Stage::Under);
                showCard_(true);
            }
            return;
        case Stage::Under:
            if (redraws_ >= UntilSeen) {
                goAway();
            }
            return;
    }
}

}  // namespace snip::ui
