#include "app/Pins.h"

#include "win/Desktops.h"
#include "win/EvenIfItFails.h"

#include <exception>
#include <utility>

namespace snip::app {

void Pins::add(SnipNumber snip, Kind kind, std::shared_ptr<const Image> picture, const Rect& where, const std::wstring& name) {
    if (const auto known = pins_.find(snip); known != pins_.end()) {
        // Asked for once more, so it is wanted. This is also how the keys get to it.
        known->second.window->bringForward();
        focus(snip);
        return;
    }
    Pin pin;
    pin.window = std::make_unique<ui::PinWindow>(
        painter_,
        ui::PinWindow::Events{.closed =
                                  [this, snip] {
                                      doors_.later([this, snip] {
                                          close(snip);
                                          doors_.closed();
                                      });
                                  },
                              .menuWanted = [this, snip](POINT at) { doors_.openMenu(snip, at); },
                              .keyWithCtrl = [this, snip](std::uint8_t key, bool isShift) { return doors_.press(snip, key, isShift); },
                              .clicked = [this, snip] { playOrPause(snip); },
                              .used =
                                  [this] {
                                      if (hint_) {
                                          hint_->go();
                                      }
                                  }},
        std::move(picture), where, look_,
        ui::PinWindow::Options{
            .name = name, .onEveryDesktop = onEveryDesktop_, .plays = kind == Kind::Gif, .frame = frame_, .unseen = isUnseen_});
    if (kind == Kind::Gif) {
        // For those who have told Windows that they don't want things to move.
        pin.gif = std::make_unique<ShownGif>(
            pin.window->window(), [window = pin.window.get()](std::shared_ptr<const Image> each) { window->setPicture(std::move(each)); },
            doors_.later, !look_.animations);
        pin.gif->setResting(rests_ != 0);
    }
    pins_[snip] = std::move(pin);
}

void Pins::explain(SnipNumber snip) {
    if (const auto known = pins_.find(snip); known != pins_.end() && !isOnAnotherDesktop(known->second.window->window())) {
        evenIfItFails([&] { hint_ = std::make_unique<ui::PinHint>(known->second.window->window(), painter_.fonts(), look_, isUnseen_); });
    }
}

void Pins::close(SnipNumber snip) {
    hint_.reset();  // whichever it is about, they know by now
    if (auto pin = pins_.extract(snip)) {
        (void)letLeave(std::move(pin.mapped()));
    }
}

void Pins::closeAll() {
    hint_.reset();
    // Finding out that nothing can move one takes a moment, so the others don't try again and go with it.
    bool canMove = true;
    for (auto& [snip, pin] : std::exchange(pins_, {})) {
        canMove = canMove && letLeave(std::move(pin));
    }
}

void Pins::end() {
    hint_.reset();
    pins_.clear();
    leaving_.clear();
}

bool Pins::letLeave(Pin pin) {
    pin.gif.reset();
    if (!look_.animations) {
        return false;
    }
    if (isOnAnotherDesktop(pin.window->window())) {
        return true;
    }
    try {
        leaving_.add(std::move(pin.window));
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

void Pins::toRealSize(SnipNumber snip) {
    if (const auto known = pins_.find(snip); known != pins_.end()) {
        known->second.window->toRealSize();
    }
}

void Pins::focus(SnipNumber snip) const {
    if (const auto* const pin = find(snip); pin && !isUnseen_) {
        SetForegroundWindow(pin->window());
    }
}

void Pins::setPicture(SnipNumber snip, std::shared_ptr<const Image> picture) {
    if (const auto known = pins_.find(snip); known != pins_.end()) {
        known->second.window->setPicture(std::move(picture));
    }
}

void Pins::play(SnipNumber snip, const std::filesystem::path& file) {
    if (const auto known = pins_.find(snip); known != pins_.end() && known->second.gif) {
        known->second.gif->play(file);
    }
}

void Pins::playOrPause(SnipNumber snip) {
    if (const auto known = pins_.find(snip); known != pins_.end() && known->second.gif) {
        known->second.gif->setPaused(!known->second.gif->isPaused());
    }
}

std::optional<bool> Pins::isPlaying(SnipNumber snip) const {
    const auto known = pins_.find(snip);
    return known == pins_.end() || !known->second.gif ? std::nullopt : std::optional(!known->second.gif->isPaused());
}

void Pins::rest(Rest reason, bool on) {
    if (reason == Rest::Choosing && on) {
        hint_.reset();  // it would lie over what is to be snipped
    }
    rests_ = on ? rests_ | static_cast<unsigned>(reason) : rests_ & ~static_cast<unsigned>(reason);
    for (const auto& [snip, pin] : pins_) {
        if (pin.gif) {
            pin.gif->setResting(rests_ != 0);
        }
    }
}

void Pins::setLook(const WindowsLook& look) {
    look_ = look;
    for (const auto& [snip, pin] : pins_) {
        pin.window->setLook(look);
    }
}

void Pins::setOnEveryDesktop(bool onEveryDesktop) {
    onEveryDesktop_ = onEveryDesktop;
    for (const auto& [snip, pin] : pins_) {
        pin.window->setOnEveryDesktop(onEveryDesktop);
    }
}

void Pins::setFrame(const PinFrame& frame) {
    frame_ = frame;
    for (const auto& [snip, pin] : pins_) {
        pin.window->setFrame(frame);
    }
}

const ui::PinWindow* Pins::find(SnipNumber snip) const noexcept {
    const auto known = pins_.find(snip);
    return known == pins_.end() ? nullptr : known->second.window.get();
}

}  // namespace snip::app
