#include "ui/LeavingPins.h"

#include "core/CardSway.h"
#include "theme/Motion.h"
#include "ui/PictureWindow.h"
#include "win/ClickThrough.h"
#include "win/Clock.h"

#include <system_error>
#include <utility>

namespace snip::ui {

namespace {

// The window right above another one, or the top if there is none that anything can be put behind.
HWND above(HWND window) {
    HWND const next = GetWindow(window, GW_HWNDPREV);
    return next && (GetWindowLongPtrW(next, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 ? next : HWND_TOPMOST;
}

void putBehind(HWND window, HWND other) {
    SetWindowPos(window, other, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

}  // namespace

LeavingPins::Leaving::Leaving(std::unique_ptr<PinWindow> closed, const graphics::Device& device, bool unseen)
    : pin(std::move(closed)),
      seen(pin->seen()),
      margin(seen.edge + seen.aroundIt),
      window(makePictureWindow(seen.place.grown(margin), unseen)),
      all(device, window.get()) {
    all.add(group);
    all.add(shadow, group);
    layers.addTo(all, group);
    all.setSmooth(shadow, true);
    if (!seen.shadow.empty()) {
        all.drawWhole(shadow, std::exchange(seen.shadow, {}), false);
    }
    all.drawWhole(layers.picture, *std::exchange(seen.picture, {}), false);
    // Over the pin, and it looks as before. What shows through in places would be there twice, so that waits.
    if (seen.isSolid) {
        place();
    }
    all.show();
    letMouseThrough(window.get(), true);
    // Not above anything that lies over the pin. Mostly that is only this new window itself, and then it is right.
    if (HWND const next = above(pin->window()); next != window.get()) {
        putBehind(window.get(), next);
    }
    ShowWindow(window.get(), SW_SHOWNOACTIVATE);
}

void LeavingPins::Leaving::place() {
    layers.place(all, {margin, margin, margin + seen.place.width(), margin + seen.place.height()}, seen.edge, seen.color);
}

void LeavingPins::Leaving::go() {
    if (shadow.surface) {
        all.put(shadow, {0, 0});
    }
    place();
    all.setSmooth(layers.picture, true);
    CardMotion motion;
    motion.scale = motion::pin::Shrinks;
    motion.opacity = motion::pin::Fades.times(seen.opacity);
    constexpr double Straight = 1000;  // it doesn't turn, so it is all the same from how far it is seen
    all.turn(group, motion, layers.picture.place, Straight);
    all.show();
    HWND const next = above(window.get());
    pin.reset();
    putBehind(window.get(), next);  // another pin has come to the front if Windows has given it the keys now
}

LeavingPins::LeavingPins(PinPainter& painter, bool unseen) : painter_(painter), isUnseen_(unseen), eachRedraw_([this] { redrawn(); }) {}

void LeavingPins::add(std::unique_ptr<PinWindow> pin) {
    pin->stopHearing();
    auto chip = painter_.chip();
    leaving_.push_back(std::make_unique<Leaving>(std::move(pin), chip->get(LongestWaitForChip), isUnseen_));
    chip_ = std::move(chip);
    eachRedraw_.start();
}

void LeavingPins::clear() {
    eachRedraw_.stop();
    leaving_.clear();
    chip_.reset();
}

void LeavingPins::redrawn() {
    std::erase_if(leaving_, [](const std::unique_ptr<Leaving>& one) {
        if (!one->pin) {
            return now() >= one->all.restsAt();
        }
        if (++one->redraws >= UntilSeen) {
            try {
                one->go();
            } catch (const std::system_error&) {  // the graphics chip was reset, so it goes at once
                return true;
            }
        }
        return false;
    });
    if (leaving_.empty()) {
        clear();
    }
}

}  // namespace snip::ui
