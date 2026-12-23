#include "core/Settings.h"

#include <algorithm>
#include <span>

namespace snip {

namespace {

using Page = SettingsPage;

struct Switch {
    const wchar_t* name;  // never used again for something else
    bool Settings::* value;
    Page page;
    bool isExtra = false;                 // Windows' own tool doesn't have it
    bool Settings::* onlyWith = nullptr;  // means nothing while this one is off
};

struct Choice {
    const wchar_t* name;
    int Settings::* value;
    Page page;
    std::span<const int> allowed;
};

constexpr Switch Switches[] = {
    {L"GifButton", &Settings::gifButton, Page::General, true},
    {L"DelayButton", &Settings::delayButton, Page::General, true},
    {L"PanelButton", &Settings::panelButton, Page::General, true},
    {L"FolderButton", &Settings::folderButton, Page::General, true},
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
    {L"PreviewPin", &Settings::previewPin, Page::Preview, true},
    {L"PreviewDraw", &Settings::previewDraw, Page::Preview, true},
    {L"PreviewMove", &Settings::previewMove, Page::Preview, true},
    {L"PinOnEveryDesktop", &Settings::pinOnEveryDesktop, Page::Pins},
    {L"KeepSnipsForADay", &Settings::keepSnipsForADay, Page::Folders},
    {L"TakeShortcut", &Settings::takeShortcut, Page::Shortcuts},
    {L"GifPointer", &Settings::gifPointer, Page::Gif},
};

// GIF counts time in hundredths of a second, and only these rates fit it evenly.
constexpr int GifRates[] = {10, 20, 33, 50};
constexpr Choice Choices[] = {
    {L"GifFramesPerSecond", &Settings::gifFramesPerSecond, Page::Gif, GifRates},
};

constexpr Settings NewInstall{};

// Whether a test holds for everything that Windows' own tool doesn't have.
template <typename Test>
bool allExtras(Test test) noexcept {
    return std::ranges::all_of(Switches, [&](const Switch& each) { return !each.isExtra || test(each); });
}

}  // namespace

Look lookOf(const Settings& settings) noexcept {
    const auto isOn = [&](const Switch& each) { return settings.*each.value; };
    const auto showsNothing = [&](const Switch& each) {
        return !isOn(each) || (each.onlyWith && !(settings.*each.onlyWith));
    };
    if (allExtras(showsNothing)) {
        return Look::LikeWindows;
    }
    return allExtras(isOn) ? Look::WithExtras : Look::Custom;
}

void applyLook(Settings& settings, Look look) noexcept {
    if (look == Look::Custom) {
        return;
    }
    for (const Switch& each : Switches) {
        if (each.isExtra) {
            settings.*each.value = look == Look::WithExtras;
        }
    }
}

void resetPage(Settings& settings, SettingsPage page) noexcept {
    const bool likeWindows = lookOf(settings) == Look::LikeWindows;
    for (const Switch& each : Switches) {
        if (each.page == page) {
            settings.*each.value = NewInstall.*each.value && !(likeWindows && each.isExtra);
        }
    }
    for (const Choice& each : Choices) {
        if (each.page == page) {
            settings.*each.value = NewInstall.*each.value;
        }
    }
}

Settings loadSettings(const ReadValue& read) {
    Settings settings;
    for (const Switch& each : Switches) {
        if (const auto value = read(each.name); value && *value <= 1) {
            settings.*each.value = *value == 1;
        }
    }
    for (const Choice& each : Choices) {
        const auto value = read(each.name);
        const auto known = std::ranges::find_if(
            each.allowed, [&](int allowed) { return value == static_cast<std::uint32_t>(allowed); });
        if (known != each.allowed.end()) {
            settings.*each.value = *known;
        }
    }
    return settings;
}

void saveSettings(const Settings& settings, const Settings& before, const WriteValue& write) {
    for (const Switch& each : Switches) {
        if (settings.*each.value != before.*each.value) {
            write(each.name, settings.*each.value ? 1 : 0);
        }
    }
    for (const Choice& each : Choices) {
        if (settings.*each.value != before.*each.value) {
            write(each.name, static_cast<std::uint32_t>(settings.*each.value));
        }
    }
}

}  // namespace snip
