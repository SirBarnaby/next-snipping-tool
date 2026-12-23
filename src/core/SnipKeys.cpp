#include "core/SnipKeys.h"

#include <utility>

namespace snip {

using namespace std::chrono_literals;
using Kind = KeyAction::Kind;

namespace {

// Windows' virtual key codes, so that this needs no Windows headers.
constexpr std::uint8_t KeyTab = 0x09;
constexpr std::uint8_t KeyEnter = 0x0D;
constexpr std::uint8_t KeyShift = 0x10;
constexpr std::uint8_t KeyEscape = 0x1B;
constexpr std::uint8_t KeySpace = 0x20;
constexpr std::uint8_t KeyLeft = 0x25;
constexpr std::uint8_t KeyUp = 0x26;
constexpr std::uint8_t KeyRight = 0x27;
constexpr std::uint8_t KeyDown = 0x28;
constexpr std::uint8_t KeyLeftWin = 0x5B;
constexpr std::uint8_t KeyRightWin = 0x5C;
constexpr std::uint8_t KeyPad0 = 0x60;
constexpr std::uint8_t KeyPad9 = 0x69;
constexpr std::uint8_t KeyF6 = 0x75;
constexpr std::uint8_t KeyLeftShift = 0xA0;
constexpr std::uint8_t KeyRightShift = 0xA1;

// A held key repeats after a second at most. A longer gap means that letting go was not seen.
constexpr auto LongestRepeat = 1500ms;

constexpr bool isWin(std::uint8_t key) {
    return key == KeyLeftWin || key == KeyRightWin;
}
constexpr bool isShift(std::uint8_t key) {
    return key == KeyShift || key == KeyLeftShift || key == KeyRightShift;
}

// With Num Lock on, holding Shift turns the digits of the number pad into these.
constexpr std::optional<int> shiftedPadDigit(std::uint8_t key) {
    switch (key) {
        case 0x2D: return 0;  // Insert
        case 0x23: return 1;  // End
        case KeyDown: return 2;
        case 0x22: return 3;  // Page Down
        case KeyLeft: return 4;
        case 0x0C: return 5;  // Clear
        case KeyRight: return 6;
        case 0x24: return 7;  // Home
        case KeyUp: return 8;
        case 0x21: return 9;  // Page Up
        default: return std::nullopt;
    }
}

constexpr std::optional<int> digit(const KeyEvent& event) {
    if (event.key >= '0' && event.key <= '9') {
        return event.key - '0';
    }
    if (event.key >= KeyPad0 && event.key <= KeyPad9) {
        return event.key - KeyPad0;
    }
    return event.numLock && !event.extended ? shiftedPadDigit(event.key) : std::nullopt;
}

// Windows' own shortcuts keep working while an area is chosen, and so do the keys for sound,
// brightness and locks.
constexpr bool belongsToWindows(const KeyEvent& event) {
    const std::uint8_t key = event.key;
    const bool switchesPrograms = (event.alt && (key == KeyTab || key == KeyEscape)) || (event.ctrl && key == KeyEscape);
    const bool isModifier = (key >= 0x10 && key <= 0x12) || (key >= 0xA0 && key <= 0xA5);
    const bool isLock = key == 0x14 || key == 0x90 || key == 0x91;  // Caps, Num and Scroll Lock
    const bool isMedia = (key >= 0xA6 && key <= 0xB7) || key == 0x5F || key == 0x2C;  // also Sleep, Print Screen
    return event.win || switchesPrograms || isModifier || isLock || isMedia;
}

constexpr bool repeats(Kind kind) {
    return kind == Kind::Left || kind == Kind::Right || kind == Kind::Up || kind == Kind::Down;
}

std::optional<KeyAction> meaning(const KeyEvent& event, const SnipKeys::View& view) {
    const bool plain = !event.ctrl && !event.alt;
    if (plain && event.key == 'S' && event.win && event.shift) {
        return view.ready ? std::optional(KeyAction{.kind = Kind::Snip}) : std::nullopt;
    }
    if (!view.open) {
        return std::nullopt;
    }
    if (plain) {
        if (const auto folder = digit(event)) {
            return KeyAction{.kind = Kind::Folder, .folder = *folder};
        }
        switch (event.key) {
            case 'E': return KeyAction{.kind = Kind::ExplorerFolder};
            case KeyTab: return KeyAction{.kind = Kind::Panel};
            case KeyF6: return KeyAction{.kind = Kind::Toolbar};
            case KeyEscape: return KeyAction{.kind = Kind::Close};
            case KeyEnter:
            case KeySpace: return KeyAction{.kind = Kind::Choose};
            case KeyLeft: return KeyAction{.kind = Kind::Left};
            case KeyRight: return KeyAction{.kind = Kind::Right};
            case KeyUp: return KeyAction{.kind = Kind::Up};
            case KeyDown: return KeyAction{.kind = Kind::Down};
            default: break;
        }
    }
    return belongsToWindows(event) ? std::nullopt : std::optional(KeyAction{.kind = Kind::Unused});
}

}  // namespace

SnipKeys::Decision SnipKeys::hear(const KeyEvent& event, const View& view) noexcept {
    const bool repeat = isRepeat(event);
    if (isWin(event.key) || isShift(event.key)) {
        return hearModifier(event, repeat);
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
    if (action->kind == Kind::Snip) {
        prepared_ = false;
    }
    return {.take = true, .hideFromStart = event.win, .action = action};
}

SnipKeys::Decision SnipKeys::hearModifier(const KeyEvent& event, bool repeat) noexcept {
    const bool win = event.win || (event.down && isWin(event.key));
    const bool shift = event.shift || (event.down && isShift(event.key));
    const bool both = win && shift && !event.ctrl && !event.alt;
    // Both keys always go on to Windows, which keeps its own count of them.
    Decision decision;
    if (both && event.down && !repeat && !prepared_) {
        prepared_ = true;
        decision.action = KeyAction{.kind = Kind::Prepare};
    } else if (!both && std::exchange(prepared_, false)) {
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
