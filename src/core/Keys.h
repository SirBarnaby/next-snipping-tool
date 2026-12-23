#pragma once

#include <chrono>
#include <cstdint>

namespace snip {

// One key going down or up, as Windows tells it before any program gets it.
struct KeyEvent {
    std::uint8_t key = 0;   // Windows' virtual key code
    bool down = false;      // also for each repeat while it is held
    bool extended = false;  // tells the arrow keys from the number pad
    bool numLock = false;
    // Whether these are held now, not counting this key itself.
    bool win = false;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    std::chrono::milliseconds time{};
};

// Windows' virtual key codes, so that whatever decides about keys needs no Windows headers.
namespace key {

inline constexpr std::uint8_t Tab = 0x09;
inline constexpr std::uint8_t Enter = 0x0D;
inline constexpr std::uint8_t Shift = 0x10;
inline constexpr std::uint8_t Ctrl = 0x11;
inline constexpr std::uint8_t Alt = 0x12;
inline constexpr std::uint8_t Escape = 0x1B;
inline constexpr std::uint8_t Space = 0x20;
inline constexpr std::uint8_t PageUp = 0x21;
inline constexpr std::uint8_t PageDown = 0x22;
inline constexpr std::uint8_t End = 0x23;
inline constexpr std::uint8_t Home = 0x24;
inline constexpr std::uint8_t Left = 0x25;
inline constexpr std::uint8_t Up = 0x26;
inline constexpr std::uint8_t Right = 0x27;
inline constexpr std::uint8_t Down = 0x28;
inline constexpr std::uint8_t PrintScreen = 0x2C;
inline constexpr std::uint8_t Insert = 0x2D;
inline constexpr std::uint8_t Delete = 0x2E;
inline constexpr std::uint8_t LeftWin = 0x5B;
inline constexpr std::uint8_t RightWin = 0x5C;
inline constexpr std::uint8_t Pad0 = 0x60;
inline constexpr std::uint8_t Pad9 = 0x69;
inline constexpr std::uint8_t F1 = 0x70;
inline constexpr std::uint8_t F4 = 0x73;
inline constexpr std::uint8_t F6 = 0x75;
inline constexpr std::uint8_t F12 = 0x7B;
inline constexpr std::uint8_t F24 = 0x87;

[[nodiscard]] constexpr bool isWin(std::uint8_t key) noexcept {
    return key == LeftWin || key == RightWin;
}
// Each is there once for either side, and once more for the left and the right one.
[[nodiscard]] constexpr bool isShift(std::uint8_t key) noexcept {
    return key == Shift || key == 0xA0 || key == 0xA1;
}
[[nodiscard]] constexpr bool isCtrl(std::uint8_t key) noexcept {
    return key == Ctrl || key == 0xA2 || key == 0xA3;
}
[[nodiscard]] constexpr bool isAlt(std::uint8_t key) noexcept {
    return key == Alt || key == 0xA4 || key == 0xA5;
}
[[nodiscard]] constexpr bool isModifier(std::uint8_t key) noexcept {
    return isWin(key) || isShift(key) || isCtrl(key) || isAlt(key);
}
[[nodiscard]] constexpr bool isLock(std::uint8_t key) noexcept {
    return key == 0x14 || key == 0x90 || key == 0x91;  // Caps, Num and Scroll Lock
}
[[nodiscard]] constexpr bool isMedia(std::uint8_t key) noexcept {
    return (key >= 0xA6 && key <= 0xB7) || key == 0x5F;  // also Sleep
}

}  // namespace key

}  // namespace snip
