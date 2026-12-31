#include "core/SnipKeys.h"

#include <utility>

namespace snip {

using namespace std::chrono_literals;
using Kind = KeyAction::Kind;

namespace {

// A held key repeats after a second at most. A longer gap means that letting go was not seen.
constexpr auto LongestRepeat = 1500ms;

// With Num Lock on, holding Shift turns the digits of the number pad into these.
constexpr std::optional<int> shiftedPadDigit(std::uint8_t which) {
    switch (which) {
        case key::Insert: return 0;
        case key::End: return 1;
        case key::Down: return 2;
        case key::PageDown: return 3;
        case key::Left: return 4;
        case 0x0C: return 5;  // Clear
        case key::Right: return 6;
        case key::Home: return 7;
        case key::Up: return 8;
        case key::PageUp: return 9;
        default: return std::nullopt;
    }
}

constexpr std::optional<int> digit(const KeyEvent& event) {
    if (event.key >= '0' && event.key <= '9') {
        return event.key - '0';
    }
    if (event.key >= key::Pad0 && event.key <= key::Pad9) {
        return event.key - key::Pad0;
    }
    return event.numLock && !event.extended ? shiftedPadDigit(event.key) : std::nullopt;
}

// Windows' own shortcuts keep working while an area is chosen, and so do the keys for sound,
// brightness and locks.
constexpr bool belongsToWindows(const KeyEvent& event) {
    const std::uint8_t which = event.key;
    const bool switchesPrograms =
        (event.alt && (which == key::Tab || which == key::Escape)) || (event.ctrl && which == key::Escape);
    return event.win || switchesPrograms || key::isModifier(which) || key::isLock(which) || key::isMedia(which) ||
           which == key::PrintScreen;
}

constexpr bool repeats(Kind kind) {
    return kind == Kind::Left || kind == Kind::Right || kind == Kind::Up || kind == Kind::Down;
}

std::optional<KeyAction> meaning(const KeyEvent& event, const SnipKeys::View& view) {
    if (view.shortcut.isOn && event.key == view.shortcut.key && hasSameModifiers(view.shortcut, event)) {
        return view.ready ? std::optional(KeyAction{.kind = Kind::Snip}) : std::nullopt;
    }
    if (!view.open) {
        return std::nullopt;
    }
    if (!event.ctrl && !event.alt) {
        if (const auto folder = digit(event)) {
            return KeyAction{.kind = Kind::Folder, .folder = *folder};
        }
        switch (event.key) {
            case 'E': return KeyAction{.kind = Kind::ExplorerFolder};
            case 'R': return KeyAction{.kind = Kind::Again};
            case 'C': return KeyAction{.kind = Kind::Color};
            case key::Tab: return KeyAction{.kind = Kind::Panel};
            case key::F6: return KeyAction{.kind = Kind::Toolbar};
            case key::F1: return KeyAction{.kind = Kind::Help};
            case key::Escape: return KeyAction{.kind = Kind::Close};
            case key::Enter:
            case key::Space: return KeyAction{.kind = Kind::Choose};
            case key::Left: return KeyAction{.kind = Kind::Left};
            case key::Right: return KeyAction{.kind = Kind::Right};
            case key::Up: return KeyAction{.kind = Kind::Up};
            case key::Down: return KeyAction{.kind = Kind::Down};
            default: break;
        }
    }
    return belongsToWindows(event) ? std::nullopt : std::optional(KeyAction{.kind = Kind::Unused});
}

}  // namespace

SnipKeys::Decision SnipKeys::hear(const KeyEvent& event, const View& view) noexcept {
    const bool repeat = isRepeat(event);
    if (key::isModifier(event.key)) {
        return hearModifier(event, view.shortcut, repeat);
    }
    bool& taken = taken_[event.key];
    if (!event.down) {
        // Whoever got the press must get the release too.
        return {.take = std::exchange(taken, false), .hideFromStart = false, .action = {}};
    }
    const auto action = meaning(event, view);
    if (repeat) {
        // Stays with whoever got the press, also when the view has opened or closed since.
        if (!taken || !action || !repeats(action->kind)) {
            return {.take = taken, .hideFromStart = false, .action = {}};
        }
        return {.take = true, .hideFromStart = false, .action = KeyAction{.kind = action->kind, .isRepeat = true}};
    }
    taken = action.has_value();
    if (!taken) {
        const bool wasPrepared = std::exchange(prepared_, false);
        return {.take = false,
                .hideFromStart = false,
                .action = wasPrepared ? std::optional(KeyAction{.kind = Kind::Release}) : std::nullopt};
    }
    return {.take = true, .hideFromStart = event.win || event.alt, .action = action};
}

SnipKeys::Decision SnipKeys::hearModifier(const KeyEvent& event, const Shortcut& shortcut, bool repeat) noexcept {
    KeyEvent held = event;
    held.win = event.win || (event.down && key::isWin(event.key));
    held.shift = event.shift || (event.down && key::isShift(event.key));
    held.ctrl = event.ctrl || (event.down && key::isCtrl(event.key));
    held.alt = event.alt || (event.down && key::isAlt(event.key));
    // One key alone is pressed all the time, for something else.
    const bool isTelling = int{shortcut.win} + int{shortcut.shift} + int{shortcut.ctrl} + int{shortcut.alt} >= 2;
    const bool allHeld = shortcut.isOn && isTelling && hasSameModifiers(shortcut, held);
    // They always go on to Windows, which keeps its own count of them.
    Decision decision;
    if (allHeld && event.down && !repeat && !prepared_) {
        prepared_ = true;
        decision.action = KeyAction{.kind = Kind::Prepare};
    } else if (!allHeld && std::exchange(prepared_, false)) {
        decision.action = KeyAction{.kind = Kind::Release};
    }
    return decision;
}

bool SnipKeys::isRepeat(const KeyEvent& event) noexcept {
    const auto before = std::exchange(lastDown_[event.key], event.down ? std::optional(event.time) : std::nullopt);
    return event.down && before && event.time - *before < LongestRepeat;
}

void SnipKeys::forget() noexcept {
    prepared_ = false;
    taken_.fill(false);
    lastDown_.fill(std::nullopt);
}

std::uint32_t ViewWatch::asked(KeyAction::Kind kind, std::chrono::milliseconds now) noexcept {
    if (asked_ == seen_) {
        waitingSince_ = now;
    }
    opening_ = opening_ || kind == Kind::Snip;
    return ++asked_;
}

SnipKeys::View ViewWatch::view(bool ready, bool open, std::uint32_t answered, std::chrono::milliseconds now) noexcept {
    const bool answers = waited(answered, now) < Patience;
    // Once everything is answered, what the view said about itself counts again. Until then the
    // keys right after the shortcut are for the view that is about to open.
    opening_ = opening_ && isWaiting(answered);
    return {.ready = ready && answers, .open = (open || opening_) && answers};
}

bool ViewWatch::isStuck(std::uint32_t answered, std::chrono::milliseconds now) noexcept {
    return waited(answered, now) >= GivesUp;
}

std::chrono::milliseconds ViewWatch::waited(std::uint32_t answered, std::chrono::milliseconds now) noexcept {
    if (answered != seen_) {
        seen_ = answered;
        waitingSince_ = now;
    }
    return isWaiting(answered) ? now - waitingSince_ : std::chrono::milliseconds{};
}

}  // namespace snip
