#include "ui/SwayWindow.h"

#include "theme/Look.h"
#include "ui/PictureWindow.h"
#include "win/ClickThrough.h"
#include "win/Clock.h"

#include <algorithm>
#include <system_error>
#include <utility>

namespace snip::ui {

namespace {

constexpr int Room = 12;  // around the card at 100%. The corner that comes nearest needs 8, and its soft edge 1.

}  // namespace

SwayWindow::Shown::Shown(const graphics::Device& device, const Card& card, bool unseen)
    : place(card.place),
      edge(card.edge),
      room(look::scaled(Room, card.dpi)),
      distance(look::scaled(static_cast<int>(motion::card::SeenFrom), card.dpi)),
      window(makePictureWindow(area(), unseen)),
      all(device, window.get()) {
    all.add(turned);
    all.add(picture, turned);
    all.setSmooth(picture, true);
}

Rect SwayWindow::Shown::area() const {
    Rect area = place.grown(room);
    area.right = std::clamp(edge, area.left, area.right);
    return area;
}

SwayWindow::SwayWindow(ShowCard showCard, bool unseen)
    : showCard_(std::move(showCard)), isUnseen_(unseen), eachRedraw_([this] { redrawn(); }) {}

SwayWindow::~SwayWindow() = default;

void SwayWindow::getReady() {
    if (!device_) {
        device_.emplace();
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
    return tryTo([&] {
        getReady();
        const graphics::Device& device = device_->get(LongestWaitForChip);
        enter(Stage::Over);
        shown_.emplace(device, card, isUnseen_);
        draw(card.picture);
        shown_->all.show();
        if (card.window) {
            putRightAbove(shown_->window.get(), card.window);
        }
        ShowWindow(shown_->window.get(), SW_SHOWNOACTIVATE);
        eachRedraw_.start();
    });
}

void SwayWindow::draw(const Image& picture) {
    shown_->all.drawWhole(shown_->picture, picture, true);
    shown_->all.put(shown_->picture, {shown_->room, shown_->room});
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
        goOff();
    }
}

void SwayWindow::goOff() {
    letMouseThrough(shown_->window.get(), true);  // to anyone's window, since the card is gone from below it
    go(sway_.leave(now()));
}

void SwayWindow::end() {
    // One that leaves may still have the card under it, and somebody has to take that away.
    if (shown_ && (stage_ == Stage::Alone || isLeaving_)) {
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
        const Rect all = shown_->area();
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
                    goOff();
                }
            }
            return;
        case Stage::Alone:
            if (shown_->all.isLost()) {
                end();  // nobody would see either of the two
            } else if (now() < shown_->all.restsAt()) {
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
