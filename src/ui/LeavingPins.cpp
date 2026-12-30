#include "ui/LeavingPins.h"

#include "core/CardSway.h"
#include "theme/Motion.h"
#include "ui/PictureWindow.h"
#include "win/OutOfPictures.h"

#include <chrono>
#include <system_error>
#include <utility>

namespace snip::ui {

namespace {

Rect around(const Rect& place, int room) noexcept {
    return {place.left - room, place.top - room, place.right + room, place.bottom + room};
}

void draw(graphics::Composition& all, graphics::Composition::Layer& layer, const Image& picture) {
    const Rect whole = picture.whole();
    all.makeRoom(layer, whole.width(), whole.height(), false);
    all.draw(layer, picture, whole);
}

}  // namespace

LeavingPins::Leaving::Leaving(std::unique_ptr<PinWindow> closed, const graphics::Device& device, bool unseen)
    : pin(std::move(closed)),
      seen(pin->seen()),
      window(makePictureWindow(around(seen.place, seen.aroundIt), Clicks::GoToAnyone, unseen)),
      all(device, window.get()) {
    if (!unseen) {
        markOutOfPictures(window.get());
    }
    all.add(group);
    all.add(shadow, group);
    all.add(picture, group);
    all.setSmooth(shadow, true);
    all.setSmooth(picture, true);
    if (!seen.shadow.empty()) {
        draw(all, shadow, std::exchange(seen.shadow, {}));
    }
    draw(all, picture, std::exchange(seen.picture, {}));
    // Over the pin, and it looks as before. What shows through in places would be there twice, so that waits.
    if (seen.isSolid) {
        all.put(picture, {seen.aroundIt, seen.aroundIt});
    }
    all.show();
    // Not above anything that lies over the pin
    HWND const above = GetWindow(pin->window(), GW_HWNDPREV);
    const bool isTopmost = above && (GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    SetWindowPos(window.get(), isTopmost ? above : HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

LeavingPins::LeavingPins(PinPainter& painter, bool unseen) : painter_(painter), isUnseen_(unseen), eachRedraw_([this] { redrawn(); }) {}

void LeavingPins::add(std::unique_ptr<PinWindow> pin) {
    pin->stopHearing();
    leaving_.push_back(std::make_unique<Leaving>(std::move(pin), painter_.chip().get(LongestWaitForChip), isUnseen_));
    eachRedraw_.start();
}

void LeavingPins::clear() {
    eachRedraw_.stop();
    leaving_.clear();
}

void LeavingPins::go(Leaving& one) {
    const int margin = one.seen.aroundIt;
    if (one.shadow.surface) {
        one.all.put(one.shadow, {0, 0});
    }
    one.all.put(one.picture, {margin, margin});
    CardMotion motion;
    motion.scale = motion::pin::Shrinks;
    motion.opacity = motion::pin::Fades.times(one.seen.opacity);
    constexpr double Straight = 1000;  // it doesn't turn, so it is all the same from how far it is seen
    one.all.turn(one.group, motion, {margin, margin, margin + one.seen.place.width(), margin + one.seen.place.height()}, Straight);
    one.all.show();
    one.pin.reset();
    // A moment more, since Windows begins with its next redraw.
    one.goneAt = now() + motion.lasts() + std::chrono::milliseconds(50);
}

void LeavingPins::redrawn() {
    std::erase_if(leaving_, [](const std::unique_ptr<Leaving>& one) {
        if (!one->pin) {
            return now() >= one->goneAt;
        }
        if (++one->redraws >= UntilSeen) {
            try {
                go(*one);
            } catch (const std::system_error&) {  // the graphics chip was reset, so it goes at once
                return true;
            }
        }
        return false;
    });
    if (leaving_.empty()) {
        eachRedraw_.stop();
        painter_.chip().forget();
    }
}

}  // namespace snip::ui
