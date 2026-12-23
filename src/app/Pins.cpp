#include "app/Pins.h"

#include <utility>

namespace snip::app {

void Pins::add(SnipNumber snip, std::shared_ptr<const Image> picture, const Rect& where, const std::wstring& name) {
    if (const auto known = pins_.find(snip); known != pins_.end()) {
        known->second->bringForward();
        return;
    }
    pins_[snip] = std::make_unique<ui::PinWindow>(
        painter_,
        ui::PinWindow::Events{.closed = [this, snip] { doors_.later([this, snip] { close(snip); }); },
                              .menuWanted = [this, snip](POINT at) { doors_.openMenu(snip, at); },
                              .copyWanted = [this, snip] { doors_.copy(snip); }},
        std::move(picture), where, look_,
        ui::PinWindow::Options{.name = name, .onEveryDesktop = onEveryDesktop_, .unseen = isUnseen_});
}

void Pins::close(SnipNumber snip) {
    pins_.erase(snip);
}

void Pins::closeAll() {
    pins_.clear();
}

void Pins::toRealSize(SnipNumber snip) {
    if (const auto known = pins_.find(snip); known != pins_.end()) {
        known->second->toRealSize();
    }
}

void Pins::setPicture(SnipNumber snip, std::shared_ptr<const Image> picture) {
    if (const auto known = pins_.find(snip); known != pins_.end()) {
        known->second->setPicture(std::move(picture));
    }
}

void Pins::setLook(const WindowsLook& look) {
    look_ = look;
    for (const auto& [snip, pin] : pins_) {
        pin->setLook(look);
    }
}

void Pins::setOnEveryDesktop(bool onEveryDesktop) {
    onEveryDesktop_ = onEveryDesktop;
    for (const auto& [snip, pin] : pins_) {
        pin->setOnEveryDesktop(onEveryDesktop);
    }
}

const ui::PinWindow* Pins::find(SnipNumber snip) const noexcept {
    const auto known = pins_.find(snip);
    return known == pins_.end() ? nullptr : known->second.get();
}

}  // namespace snip::app
