#pragma once

#include <winrt/Windows.System.h>

namespace snip::controls {

// The arrow keys and where they point, for whatever they move.

[[nodiscard]] constexpr bool isArrow(winrt::Windows::System::VirtualKey key) noexcept {
    using winrt::Windows::System::VirtualKey;
    return key >= VirtualKey::Left && key <= VirtualKey::Down;
}

struct Direction {
    int right = 0;
    int down = 0;
};

// Nowhere for any other key.
[[nodiscard]] constexpr Direction directionOf(winrt::Windows::System::VirtualKey key) noexcept {
    using winrt::Windows::System::VirtualKey;
    switch (key) {
        case VirtualKey::Left: return {.right = -1};
        case VirtualKey::Right: return {.right = 1};
        case VirtualKey::Up: return {.down = -1};
        case VirtualKey::Down: return {.down = 1};
        default: return {};
    }
}

}  // namespace snip::controls
