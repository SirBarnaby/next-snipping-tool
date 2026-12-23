#pragma once

#include "core/Keys.h"

#include <cstdint>
#include <optional>
#include <string>

namespace snip {

// Keys that do something wherever they are pressed.
struct Shortcut {
    std::uint8_t key = 0;  // Windows' virtual key code
    bool win = false;
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
    bool isOn = true;  // off, it still remembers its keys

    friend bool operator==(const Shortcut&, const Shortcut&) = default;
};

[[nodiscard]] bool hasSameKeys(const Shortcut& one, const Shortcut& other) noexcept;
// What is held besides its key, and nothing else.
[[nodiscard]] bool hasSameModifiers(const Shortcut& shortcut, const KeyEvent& held) noexcept;
// Whether nobody would miss these keys. Win, or two of the others, or Print Screen. With less it
// would take a letter or something like Ctrl+C away from every program.
[[nodiscard]] bool canBeShortcut(const Shortcut& shortcut) noexcept;
// As people write it, such as Win+Shift+D. Only for one that can be a shortcut.
[[nodiscard]] std::wstring keysOf(const Shortcut& shortcut);

// As one number, for the settings. Nothing for a number that means no shortcut.
[[nodiscard]] std::uint32_t toNumber(const Shortcut& shortcut) noexcept;
[[nodiscard]] std::optional<Shortcut> shortcutFrom(std::uint32_t number) noexcept;

// Hears the keys while someone chooses new ones, before any program and Windows itself do. So
// Win+E can be pressed without opening anything.
class NewKeys {
public:
    struct Decision {
        bool take = false;           // nobody else may get this key
        bool hideFromStart = false;  // as in SnipKeys
        // Once its key is let go. Held any longer, it would set off what it was just chosen for.
        std::optional<Shortcut> chosen;
        bool isCancelled = false;  // Esc
    };
    [[nodiscard]] Decision hear(const KeyEvent& event) noexcept;

private:
    std::optional<Shortcut> pressed_;
};

}  // namespace snip
