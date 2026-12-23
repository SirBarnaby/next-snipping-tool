#pragma once

#include "core/Keys.h"

#include <windows.h>

namespace snip::keys {

// The key that keeps Start closed after a shortcut with Win. It means nothing to Windows.
struct SilentKey {
    WORD key = 0xE8;
    bool press = true;  // or only let it go, as PowerToys does with 0xFF
};

// What Windows tells a listener, with the keys that are held at this moment.
[[nodiscard]] KeyEvent readKey(const KBDLLHOOKSTRUCT& key) noexcept;
// Without it Start opens when Win is let go, or a menu when Alt is, because Windows never saw the
// key that was pressed with it.
void hideFromStart(const SilentKey& silentKey = {}) noexcept;
// Whether it is one that hideFromStart() has sent. Those are for Windows alone.
[[nodiscard]] bool isSilentKey(const KBDLLHOOKSTRUCT& key) noexcept;

}  // namespace snip::keys
