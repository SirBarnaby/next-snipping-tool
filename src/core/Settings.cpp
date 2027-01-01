#include "core/Settings.h"

#include <algorithm>
#include <iterator>
#include <span>

namespace snip {

namespace {

using Page = SettingsPage;

struct Choice {
    const wchar_t* name;
    int Settings::* value;
    Page page;
    std::span<const int> allowed;
};

// The look is worked out from the switches. This only says what they meant when they were stored.
constexpr wchar_t WasLikeWindows[] = L"LikeWindows";
constexpr wchar_t ProDrawing[] = L"ProDrawing";
// What there was before Easy and Pro: four tools beside Windows' own pens, unless they were turned off.
constexpr wchar_t DrawTools[] = L"DrawTools";

constexpr SettingSwitch Switches[] = {
    {L"GifButton", &Settings::gifButton, Page::General, true},
    {L"DelayButton", &Settings::delayButton, Page::General, true},
    {L"PanelButton", &Settings::panelButton, Page::General, true},
    {L"FolderButton", &Settings::folderButton, Page::General, true},
    {L"SettingsButton", &Settings::settingsButton, Page::General, true},
    {L"PointerInSnips", &Settings::pointerInSnips, Page::General},
    {L"Hints", &Settings::hints, Page::General, true},
    {ProDrawing, &Settings::proDrawing, Page::General, true, nullptr, true},
    {L"TrayIcon", &Settings::trayIcon, Page::General, true},
    {L"ExplorerMenu", &Settings::explorerMenu, Page::Folders, true},
    {L"GuideLines", &Settings::guideLines, Page::Panel, true},
    {L"Panel", &Settings::showPanel, Page::Panel, true},
    {L"PanelMagnifier", &Settings::panelMagnifier, Page::Panel, true, &Settings::showPanel},
    {L"PanelPosition", &Settings::panelPosition, Page::Panel, true, &Settings::showPanel},
    {L"PanelSize", &Settings::panelSize, Page::Panel, true, &Settings::showPanel},
    {L"PanelColor", &Settings::panelColor, Page::Panel, true, &Settings::showPanel},
    {L"PanelFolder", &Settings::panelFolder, Page::Panel, true, &Settings::showPanel},
    {L"UseAccent", &Settings::useAccent, Page::Panel},
    {L"PanelInCorner", &Settings::panelInCorner, Page::Panel},
    {L"PanelMinimal", &Settings::panelMinimal, Page::Panel},
    {L"PreviewPin", &Settings::previewPin, Page::Preview, true},
    {L"PreviewDraw", &Settings::previewDraw, Page::Preview, true},
    {L"PreviewMove", &Settings::previewMove, Page::Preview, true},
    {L"PreviewMore", &Settings::previewMore, Page::Preview, true},
    {L"Sound", &Settings::sound, Page::Preview},
    {L"PinOnEveryDesktop", &Settings::pinOnEveryDesktop, Page::Pins},
    {L"PinShadow", &Settings::pinShadow, Page::Pins},
    {L"KeepSnipsForADay", &Settings::keepSnipsForADay, Page::Folders},
    {L"GifPointer", &Settings::gifPointer, Page::Gif},
};

// GIF counts time in hundredths of a second, and only these rates fit it evenly.
constexpr int GifRates[] = {5, 10, 20, 25, 33, 50};
constexpr int GifUpdateRates[] = {1, 2, 5, 10};
constexpr int PinBorders[] = {0, 1, 3};
constexpr int PinBorderColors[] = {0, 1};
constexpr Choice Choices[] = {
    {L"PinBorder", &Settings::pinBorder, Page::Pins, PinBorders},
    {L"PinBorderColor", &Settings::pinBorderColor, Page::Pins, PinBorderColors},
    {L"GifFramesPerSecond", &Settings::gifFramesPerSecond, Page::Gif, GifRates},
    {L"GifUpdatesPerSecond", &Settings::gifUpdatesPerSecond, Page::Gif, GifUpdateRates},
};

constexpr ShortcutSetting Shortcuts[] = {
    {L"TakeKeys", &Settings::takeKeys},
    {L"PinKeys", &Settings::pinKeys},
    {L"SaveKeys", &Settings::saveKeys},
    {L"GifKeys", &Settings::gifKeys},
};

constexpr Settings NewInstall{};

// Whether a test holds for everything that Windows' own tool doesn't have.
template <typename Test>
bool allExtras(Test test) noexcept {
    return std::ranges::all_of(Switches, [&](const SettingSwitch& each) { return !each.isExtra || test(each); });
}

}  // namespace

std::span<const SettingSwitch> settingSwitches() noexcept {
    return Switches;
}

std::span<const ShortcutSetting> shortcutSettings() noexcept {
    return Shortcuts;
}

Shortcut Settings::* otherWithSameKeys(const Settings& settings, Shortcut Settings::* one, const Shortcut& keys) noexcept {
    const auto found = std::ranges::find_if(Shortcuts, [&](const ShortcutSetting& each) {
        const Shortcut& other = settings.*each.value;
        return each.value != one && other.isOn && hasSameKeys(other, keys);
    });
    return found == std::end(Shortcuts) ? nullptr : found->value;
}

std::span<const int> pinBorders() noexcept {
    return PinBorders;
}

std::span<const int> pinBorderColors() noexcept {
    return PinBorderColors;
}

std::span<const int> gifRates() noexcept {
    return GifRates;
}

std::span<const int> gifUpdateRates() noexcept {
    return GifUpdateRates;
}

Look lookOf(const Settings& settings) noexcept {
    const auto isOn = [&](const SettingSwitch& each) { return settings.*each.value; };
    const auto showsNothing = [&](const SettingSwitch& each) {
        return !isOn(each) || (each.onlyWith && !(settings.*each.onlyWith));
    };
    if (allExtras(showsNothing)) {
        return Look::LikeWindows;
    }
    return allExtras([&](const SettingSwitch& each) { return each.isEither || isOn(each); }) ? Look::WithExtras : Look::Custom;
}

void applyLook(Settings& settings, Look look) noexcept {
    if (look == Look::Custom) {
        return;
    }
    for (const SettingSwitch& each : Switches) {
        if (each.isExtra) {
            settings.*each.value = look == Look::WithExtras && (!each.isEither || settings.*each.value);
        }
    }
}

void copyExtras(Settings& to, const Settings& from) noexcept {
    for (const SettingSwitch& each : Switches) {
        if (each.isExtra) {
            to.*each.value = from.*each.value || (each.isEither && to.*each.value);
        }
    }
}

void resetPage(Settings& settings, SettingsPage page) noexcept {
    const bool likeWindows = lookOf(settings) == Look::LikeWindows;
    for (const SettingSwitch& each : Switches) {
        if (each.page == page) {
            settings.*each.value = NewInstall.*each.value && !(likeWindows && each.isExtra);
        }
    }
    for (const Choice& each : Choices) {
        if (each.page == page) {
            settings.*each.value = NewInstall.*each.value;
        }
    }
    if (page == Page::Shortcuts) {
        for (const ShortcutSetting& each : Shortcuts) {
            settings.*each.value = NewInstall.*each.value;
        }
    }
}

Settings loadSettings(const ReadValue& read) {
    Settings settings;
    Settings withoutNew;  // the same, but with every extra off that nobody has ever chosen
    for (const SettingSwitch& each : Switches) {
        if (const auto value = read(each.name); value && *value <= 1) {
            settings.*each.value = withoutNew.*each.value = *value == 1;
        } else if (each.isExtra) {
            withoutNew.*each.value = false;
        }
    }
    // It was stored by a version that didn't have all of today's extras. They have to be off too.
    if (read(WasLikeWindows) == 1u && lookOf(withoutNew) == Look::LikeWindows) {
        settings = withoutNew;
    }
    for (const Choice& each : Choices) {
        const auto value = read(each.name);
        const auto known = std::ranges::find_if(
            each.allowed, [&](int allowed) { return value == static_cast<std::uint32_t>(allowed); });
        if (known != each.allowed.end()) {
            settings.*each.value = *known;
        }
    }
    for (const ShortcutSetting& each : Shortcuts) {
        const auto value = read(each.name);
        if (const auto keys = value ? shortcutFrom(*value) : std::nullopt) {
            settings.*each.value = *keys;
        }
    }
    return settings;
}

void bringUpToDate(bool isNew, const ReadValue& read, const WriteValue& write) {
    if (!read(ProDrawing)) {
        const bool hadTools = read(DrawTools).value_or(read(WasLikeWindows) == 1u ? 0 : 1) != 0;
        write(ProDrawing, !isNew && hadTools ? 1 : 0);
    }
}

void saveSettings(const Settings& settings, const Settings& before, const WriteValue& write) {
    const bool isLikeWindows = lookOf(settings) == Look::LikeWindows;
    if (isLikeWindows != (lookOf(before) == Look::LikeWindows)) {
        write(WasLikeWindows, isLikeWindows ? 1 : 0);
    }
    for (const SettingSwitch& each : Switches) {
        if (settings.*each.value != before.*each.value) {
            write(each.name, settings.*each.value ? 1 : 0);
        }
    }
    for (const Choice& each : Choices) {
        if (settings.*each.value != before.*each.value) {
            write(each.name, static_cast<std::uint32_t>(settings.*each.value));
        }
    }
    for (const ShortcutSetting& each : Shortcuts) {
        if (settings.*each.value != before.*each.value) {
            write(each.name, toNumber(settings.*each.value));
        }
    }
}

bool FolderSettings::hasNumber(const std::wstring& path) const {
    return std::ranges::find(numbered, path) != numbered.end();
}

bool FolderSettings::add(const std::wstring& path) {
    const auto free = std::ranges::find_if(numbered, &std::wstring::empty);
    if (free == numbered.end() || hasNumber(path)) {
        return false;
    }
    *free = path;
    return true;
}

}  // namespace snip
