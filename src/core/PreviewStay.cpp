#include "core/PreviewStay.h"

#include <algorithm>
#include <cstdlib>

namespace snip {

void PreviewStay::show(Time now, Time stay, bool staysOpen) noexcept {
    isOpen_ = true;
    staysOpen_ = staysOpen;
    left_ = stay;
    since_ = now;
}

std::optional<PreviewStay::Time> PreviewStay::left(Time now) const noexcept {
    return runs() ? std::optional(std::max(left_ - (now - since_), Time{})) : std::nullopt;
}

void PreviewStay::set(Time now, bool& what, bool value) noexcept {
    if (const auto left = this->left(now)) {
        left_ = *left;
    }
    since_ = now;
    what = value;
}

PreviewPress::Kind PreviewPress::moveTo(Point at) noexcept {
    now_ = at;
    if (kind_ == Kind::Click) {
        const int across = at.x - start_.x;
        const int down = std::abs(at.y - start_.y);
        if (std::max(std::abs(across), down) > slack_) {
            kind_ = across > down ? Kind::Swipe : Kind::DragOut;
        }
    }
    return kind_;
}

int PreviewPress::offset() const noexcept {
    return kind_ == Kind::Swipe ? std::max(0, now_.x - start_.x) : 0;
}

Rect placePreview(const Rect& workArea, int width, int height, int fromEdge) noexcept {
    const int right = workArea.right - fromEdge;
    const int bottom = workArea.bottom - fromEdge;
    // On a screen that is too small its top must show, because that says what happened.
    const int top = std::max(workArea.top, bottom - height);
    return {right - width, top, right, top + height};
}

}  // namespace snip
