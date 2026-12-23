#include "core/Shortcut.h"

#include "text/Text.h"

#include <utility>

namespace snip {

namespace {

constexpr std::uint32_t WinBit = 0x100;
constexpr std::uint32_t CtrlBit = 0x200;
constexpr std::uint32_t AltBit = 0x400;
constexpr std::uint32_t ShiftBit = 0x800;
constexpr std::uint32_t OffBit = 0x1000;

std::wstring nameOf(std::uint8_t which) {
    if ((which >= 'A' && which <= 'Z') || (which >= '0' && which <= '9')) {
        return std::wstring(1, static_cast<wchar_t>(which));
    }
    if (which >= key::F1 && which <= key::F24) {
        return L"F" + std::to_wstring(which - key::F1 + 1);
    }
    switch (which) {
        case key::PrintScreen: return std::wstring(text(Text::PrintScreenKey));
        case key::Insert: return std::wstring(text(Text::InsertKey));
        case key::Delete: return std::wstring(text(Text::DeleteKey));
        case key::Home: return std::wstring(text(Text::HomeKey));
        case key::End: return std::wstring(text(Text::EndKey));
        case key::PageUp: return std::wstring(text(Text::PageUpKey));
        case key::PageDown: return std::wstring(text(Text::PageDownKey));
        default: return {};  // called something else on every keyboard, or needed for other things
    }
}

}  // namespace

bool hasSameKeys(const Shortcut& one, const Shortcut& other) noexcept {
    return one.key == other.key && one.win == other.win && one.ctrl == other.ctrl && one.alt == other.alt &&
           one.shift == other.shift;
}

bool hasSameModifiers(const Shortcut& shortcut, const KeyEvent& held) noexcept {
    return shortcut.win == held.win && shortcut.ctrl == held.ctrl && shortcut.alt == held.alt && shortcut.shift == held.shift;
}

bool canBeShortcut(const Shortcut& shortcut) noexcept {
    if (shortcut.key == key::PrintScreen) {
        return true;
    }
    const bool isEnough = shortcut.win || int{shortcut.ctrl} + int{shortcut.alt} + int{shortcut.shift} >= 2;
    // Windows keeps F12 for programs that look for faults in others.
    return isEnough && shortcut.key != key::F12 && !nameOf(shortcut.key).empty();
}

std::wstring keysOf(const Shortcut& shortcut) {
    std::wstring keys = nameOf(shortcut.key);
    for (const auto& [isHeld, with] : {std::pair{shortcut.shift, Text::ShiftKey},
                                       {shortcut.alt, Text::AltKey},
                                       {shortcut.ctrl, Text::CtrlKey},
                                       {shortcut.win, Text::WinKey}}) {
        if (isHeld) {
            keys = text(with, {keys});
        }
    }
    return keys;
}

std::uint32_t toNumber(const Shortcut& shortcut) noexcept {
    return shortcut.key | (shortcut.win ? WinBit : 0) | (shortcut.ctrl ? CtrlBit : 0) | (shortcut.alt ? AltBit : 0) |
           (shortcut.shift ? ShiftBit : 0) | (shortcut.isOn ? 0 : OffBit);
}

std::optional<Shortcut> shortcutFrom(std::uint32_t number) noexcept {
    const Shortcut shortcut{.key = static_cast<std::uint8_t>(number & 0xFF),
                            .win = (number & WinBit) != 0,
                            .ctrl = (number & CtrlBit) != 0,
                            .alt = (number & AltBit) != 0,
                            .shift = (number & ShiftBit) != 0,
                            .isOn = (number & OffBit) == 0};
    return toNumber(shortcut) == number && canBeShortcut(shortcut) ? std::optional(shortcut) : std::nullopt;
}

NewKeys::Decision NewKeys::hear(const KeyEvent& event) noexcept {
    const std::uint8_t which = event.key;
    if (!event.down) {
        if (!pressed_ || pressed_->key != which) {
            return {};
        }
        return {.take = true, .hideFromStart = false, .chosen = std::exchange(pressed_, std::nullopt), .isCancelled = false};
    }
    const bool plain = !event.win && !event.ctrl && !event.alt;
    // Everything that leads away from here goes on working: Tab, Alt+Tab, Alt+F4, Ctrl+Shift+Esc.
    const bool leadsAway = which == key::Tab || (which == key::Escape && !plain) || (which == key::F4 && event.alt && !event.win);
    if (key::isModifier(which) || key::isLock(which) || key::isMedia(which) || leadsAway) {
        return {};
    }
    if (plain && which == key::Escape) {
        return {.take = true, .hideFromStart = false, .chosen = {}, .isCancelled = true};
    }
    // Either of these may have pressed the button that asks for the keys, and still be held.
    if (!(plain && (which == key::Enter || which == key::Space))) {
        if (!pressed_ || pressed_->key != which) {
            pressed_ = {.key = which, .win = event.win, .ctrl = event.ctrl, .alt = event.alt, .shift = event.shift};
        }
    }
    return {.take = true, .hideFromStart = event.win || event.alt, .chosen = {}, .isCancelled = false};
}

}  // namespace snip
