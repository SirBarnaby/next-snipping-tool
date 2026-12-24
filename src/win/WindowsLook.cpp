#include "win/WindowsLook.h"

#include <algorithm>

namespace snip {

namespace {

constexpr wchar_t Personalize[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr wchar_t Dwm[] = L"Software\\Microsoft\\Windows\\DWM";
constexpr wchar_t Accessibility[] = L"Software\\Microsoft\\Accessibility";
constexpr wchar_t HighContrast[] = L"Control Panel\\Accessibility\\HighContrast";
constexpr wchar_t SystemColors[] = L"Control Panel\\Colors";
constexpr wchar_t Desktop[] = L"Control Panel\\Desktop";

look::Color systemColor(int index, double opacity = 1) noexcept {
    look::Color color = fromBlueFirst(GetSysColor(index));
    color.alpha = look::rgb(0, opacity).alpha;
    return color;
}

// The colors of the high contrast theme in use. Nothing is quiet there, and what is chosen has the color
// that the theme has for that.
look::Palette highContrastPalette() noexcept {
    const look::Color back = systemColor(COLOR_WINDOW);
    const look::Color front = systemColor(COLOR_WINDOWTEXT);
    return {.surface = back,
            .menu = back,
            .menuEdge = front,
            .text = front,
            .quietText = front,
            .separator = front,
            .button = back,
            .chosen = systemColor(COLOR_HIGHLIGHT),
            .panelEdge = front,
            .hover = systemColor(COLOR_HIGHLIGHT, 0.4),
            .pressed = systemColor(COLOR_HIGHLIGHT, 0.6),
            .chosenText = systemColor(COLOR_HIGHLIGHTTEXT),
            .edge = front};
}

bool isHighContrast() noexcept {
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof contrast;
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

}  // namespace

WindowsLook readWindowsLook() noexcept {
    WindowsLook result;
    // 1 means light. Windows itself takes a missing value for light.
    const auto isDark = [](const wchar_t* name) { return readUserNumber(Personalize, name).value_or(1) == 0; };
    result.darkApps = isDark(L"AppsUseLightTheme");
    result.darkWindows = isDark(L"SystemUsesLightTheme");
    result.apps = result.darkApps ? look::Dark : look::Light;
    result.windows = result.darkWindows ? look::Dark : look::Light;
    if (const auto accent = readUserNumber(Dwm, L"AccentColor")) {
        result.accent = fromBlueFirst(*accent);
    }
    result.textPercent = static_cast<int>(
        std::clamp<std::uint32_t>(readUserNumber(Accessibility, L"TextScaleFactor").value_or(100), 100, 225));
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    result.animations = animations != FALSE;
    result.highContrast = isHighContrast();
    SYSTEM_POWER_STATUS power{};
    const bool isSaving = GetSystemPowerStatus(&power) && power.SystemStatusFlag != 0;  // Windows leaves them out then
    result.seeThrough = readUserNumber(Personalize, L"EnableTransparency").value_or(1) != 0 && !result.highContrast && !isSaving;
    if (result.highContrast) {
        result.apps = result.windows = highContrastPalette();
        result.accent = systemColor(COLOR_HIGHLIGHT);
    }
    return result;
}

RegistryWatch watchWindowsLook() {
    return RegistryWatch({Personalize, Dwm, Accessibility, HighContrast, SystemColors, Desktop});
}

bool WindowsLookWatch::readAgain() {
    watch_.listenAgain();
    const WindowsLook now = readWindowsLook();
    if (now == look_) {
        return false;
    }
    look_ = now;
    return true;
}

}  // namespace snip
