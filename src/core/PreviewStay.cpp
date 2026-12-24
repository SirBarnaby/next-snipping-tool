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

std::optional<PreviewLeaving> previewLeaving(PreviewStay::Time since, PreviewStay::Time now, int width) noexcept {
    const double part = static_cast<double>((now - since).count()) / static_cast<double>(PreviewLeaving::Lasts.count());
    if (part >= 1) {
        return std::nullopt;
    }
    const double done = std::max(part, 0.0);
    return PreviewLeaving{.offset = static_cast<int>(done * done * width), .opacity = static_cast<std::uint8_t>(255 * (1 - done * done))};
}

Rect placePreview(const Rect& workArea, int width, int height, int fromEdge, const Rect& other) noexcept {
    const int right = workArea.right - fromEdge;
    const int bottom = workArea.bottom - fromEdge;
    // On a screen that is too small its top must show, because that says what happened.
    const int top = std::max(workArea.top, bottom - height);
    const Rect usual{right - width, top, right, top + height};
    if (other.empty() || usual.intersected(other).empty()) {
        return usual;
    }
    if (const int above = other.top - fromEdge - height; above >= workArea.top) {
        return {usual.left, above, usual.right, above + height};
    }
    if (const int beside = other.left - fromEdge - width; beside >= workArea.left) {
        return {beside, usual.top, beside + width, usual.bottom};
    }
    return usual;
}

}  // namespace snip
