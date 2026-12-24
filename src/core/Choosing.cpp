#include "core/Choosing.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

namespace snip {

namespace {

// How far an arrow key moves the pointer. One pixel for each press, and faster the longer it is
// held, so that the other side of the screen isn't a minute away.
int stepAfter(int repeats) noexcept {
    return repeats < 8 ? 1 : repeats < 25 ? 8 : 32;
}

std::int64_t distance(const Rect& rect, Point at) noexcept {
    const std::int64_t x = std::max({rect.left - at.x, 0, at.x - (rect.right - 1)});
    const std::int64_t y = std::max({rect.top - at.y, 0, at.y - (rect.bottom - 1)});
    return x * x + y * y;
}

}  // namespace

Choosing::Choosing(SnipKind kind, std::vector<Rect> screens, std::vector<SnipWindow> windows, Point pointer)
    : kind_(kind), screens_(std::move(screens)), windows_(std::move(windows)), pointer_(ontoScreens(pointer)) {}

void Choosing::setKind(SnipKind kind) noexcept {
    kind_ = kind;
    start_.reset();
    line_.clear();
}

void Choosing::moveTo(Point at) {
    pointer_ = ontoScreens(at);
    if (start_ && kind_ == SnipKind::Freeform && line_.back() != pointer_) {
        line_.push_back(pointer_);
    }
}

void Choosing::press() {
    if (state_ != State::Open) {
        return;
    }
    start_ = pointer_;
    line_.clear();
    if (kind_ == SnipKind::Freeform) {
        line_.push_back(pointer_);
    }
}

void Choosing::release() {
    if (state_ == State::Open && start_) {
        finish();
    }
}

void Choosing::finish() noexcept {
    // A click without dragging leaves, as in Windows' own tool. A window and a screen are chosen
    // by a click.
    state_ = area() ? State::Done : State::Closed;
}

void Choosing::takeAgain(const TakenArea& last) {
    Rect shown;
    for (const Rect& screen : screens_) {
        const Rect here = last.area.intersected(screen);
        shown = here.empty() ? shown : shown.empty() ? here : shown.united(here);
    }
    if (state_ != State::Open || shown.empty()) {
        return;
    }
    // A line that goes over the edge of all screens would show nothing there.
    const bool hasLine = shown == last.area && last.line.size() >= 3;
    setKind(hasLine ? SnipKind::Freeform : SnipKind::Rectangle);
    line_ = hasLine ? last.line : std::vector<Point>{};
    again_ = shown;
    state_ = State::Done;
}

bool Choosing::act(KeyAction::Kind action, bool isRepeat) {
    using Kind = KeyAction::Kind;
    steps_ = isRepeat ? steps_ + 1 : 0;
    const int step = stepAfter(steps_);
    switch (action) {
        case Kind::Left: moveTo({pointer_.x - step, pointer_.y}); return true;
        case Kind::Right: moveTo({pointer_.x + step, pointer_.y}); return true;
        case Kind::Up: moveTo({pointer_.x, pointer_.y - step}); return true;
        case Kind::Down: moveTo({pointer_.x, pointer_.y + step}); return true;
        case Kind::Close: leave(); return false;
        case Kind::Choose:
            // The first press starts the area and the second ends it. A window or a screen needs
            // only one.
            if (start_ || kind_ == SnipKind::Window || kind_ == SnipKind::FullScreen) {
                start_ = start_.value_or(pointer_);
                release();
            } else {
                press();
            }
            return false;
        default: return false;
    }
}

std::optional<Rect> Choosing::area() const noexcept {
    if (again_) {
        return again_;
    }
    switch (kind_) {
        case SnipKind::FullScreen: return screenAt(pointer_);
        case SnipKind::Window: {
            const auto found =
                std::ranges::find_if(windows_, [&](const SnipWindow& window) { return window.area.contains(pointer_); });
            // Only what is on a screen can be in a picture of it. Behind all windows is the desktop.
            const Rect screen = screenAt(pointer_);
            const Rect area = found == windows_.end() ? screen : found->area.intersected(screen);
            return area;
        }
        default: break;
    }
    const Rect area = drawn();
    return area.empty() ? std::nullopt : std::optional(area);
}

Rect Choosing::drawn() const noexcept {
    if (!start_) {
        return {};
    }
    if (kind_ == SnipKind::Rectangle) {
        Rect area = Rect::between(*start_, pointer_);
        // The pointer can't go beyond the last pixel of a screen. If it is there, that pixel
        // belongs to the area, or nobody could ever snip a whole screen by hand.
        const Rect screen = screenAt(pointer_);
        if (area.right == screen.right - 1 && area.width() > 0) {
            ++area.right;
        }
        if (area.bottom == screen.bottom - 1 && area.height() > 0) {
            ++area.bottom;
        }
        return area;
    }
    if (line_.size() < 3) {
        return {};
    }
    const auto [left, right] = std::ranges::minmax(line_, {}, &Point::x);
    const auto [top, bottom] = std::ranges::minmax(line_, {}, &Point::y);
    return {left.x, top.y, right.x + 1, bottom.y + 1};
}

Rect Choosing::screenAt(Point at) const noexcept {
    const auto found = std::ranges::min_element(screens_, {}, [&](const Rect& screen) { return distance(screen, at); });
    return found == screens_.end() ? Rect{} : *found;
}

// Between screens of different size there are places that no screen shows.
Point Choosing::ontoScreens(Point at) const noexcept {
    const Rect screen = screenAt(at);
    if (screen.empty()) {
        return at;
    }
    return {std::clamp(at.x, screen.left, screen.right - 1), std::clamp(at.y, screen.top, screen.bottom - 1)};
}

}  // namespace snip
