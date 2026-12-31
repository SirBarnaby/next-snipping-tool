#pragma once

#include "theme/AccentLine.h"
#include "theme/Look.h"
#include "win/Registry.h"

#include <chrono>
#include <cstdint>

namespace snip {

// What the user has chosen in Windows about how things look.
struct WindowsLook {
    look::Palette apps = look::Light;    // for windows, and the toolbar as on Windows' own tool
    look::Palette windows = look::Dark;  // for the tray, and the preview as on notifications
    bool darkApps = false;
    bool darkWindows = true;
    look::Color accent = look::rgb(0x0078D7);
    look::AccentShades shades;
    int textPercent = 100;  // 100 to 225, apart from the scaling of the screen
    bool highContrast = false;
    bool animations = true;

    friend bool operator==(const WindowsLook&, const WindowsLook&) = default;
};

[[nodiscard]] WindowsLook readWindowsLook() noexcept;

// Windows' own "Show notifications for", in the settings under Ease of Access.
[[nodiscard]] std::chrono::seconds notificationsStay() noexcept;

// Tells when any of it may have changed. WindowsLookWatch does the rest too.
[[nodiscard]] RegistryWatch watchWindowsLook();

// Follows it. Wait for changed(), then ask readAgain().
class WindowsLookWatch {
public:
    [[nodiscard]] HANDLE changed() const noexcept { return watch_.changed(); }
    [[nodiscard]] const WindowsLook& look() const noexcept { return look_; }
    // Whether it is another look now. Other things are kept in the same places, so often not.
    bool readAgain();

private:
    RegistryWatch watch_ = watchWindowsLook();  // first, so that nothing changes before it listens
    WindowsLook look_ = readWindowsLook();
};

// Windows keeps the accent color with blue first.
[[nodiscard]] constexpr look::Color fromBlueFirst(std::uint32_t value) noexcept {
    return {static_cast<std::uint8_t>(value & 0xFF), static_cast<std::uint8_t>(value >> 8 & 0xFF),
            static_cast<std::uint8_t>(value >> 16 & 0xFF)};
}

}  // namespace snip
