#pragma once

#include "core/Shortcut.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

namespace snip {

// The pages of the settings window, in their order.
enum class SettingsPage { General, Folders, Panel, Preview, Pins, Gif, Shortcuts, About };
inline constexpr std::size_t SettingsPages = 8;

// What can be switched and chosen, with the values of a new install. Settings.cpp has the one
// table that names each of them; loading, saving, looks and resetting all follow it.
struct Settings {
    // Toolbar buttons that Windows' own tool doesn't have
    bool gifButton = true;
    bool delayButton = true;
    bool panelButton = true;
    bool settingsButton = true;
    // Shows anyway while a folder is chosen, because snips then go somewhere else.
    bool folderButton = true;

    bool guideLines = true;
    bool showPanel = true;
    bool panelMagnifier = true;
    bool panelPosition = true;
    bool panelSize = true;
    bool panelColor = true;
    bool panelFolder = true;
    bool useAccent = true;
    bool panelInCorner = false;  // or next to the pointer
    bool panelMinimal = false;   // only where the pointer is, in two lines without a box

    bool pointerInSnips = false;
    bool hints = true;        // what the app says by itself to someone new, see core/Hints.h
    bool proDrawing = false;  // all tools for drawing on a snip, or a window like that of Windows' own tool

    bool previewPin = true;
    bool previewDraw = true;
    bool previewMove = true;
    bool previewMore = true;
    bool sound = true;  // that of a notification, as after a snip with Windows' own tool

    // Shows anyway while a GIF is recorded or a snip waits to be saved.
    bool trayIcon = true;
    bool explorerMenu = true;  // "Save snips here"

    bool pinOnEveryDesktop = true;
    int pinBorder = 1;       // how wide, and 0 for none
    int pinBorderColor = 0;  // the accent color, or 1 for gray
    bool pinShadow = true;
    bool keepSnipsForADay = true;

    Shortcut takeKeys{.key = 'S', .win = true, .shift = true};
    Shortcut pinKeys{.key = 'D', .win = true, .shift = true};
    Shortcut saveKeys{.key = 'F', .win = true, .shift = true};
    Shortcut gifKeys{.key = 'G', .win = true, .shift = true};

    bool gifPointer = true;
    int gifFramesPerSecond = 20;
    int gifUpdatesPerSecond = 1;  // of the numbers on the recording bar

    friend bool operator==(const Settings&, const Settings&) = default;
};

struct SettingSwitch {
    const wchar_t* name;  // as it is stored. Never used again for something else
    bool Settings::* value;
    SettingsPage page;
    bool isExtra = false;                 // Windows' own tool doesn't have it
    bool Settings::* onlyWith = nullptr;  // means nothing while this one is off
    bool isEither = false;                // an extra that With extras has or not, and leaves as it is
};
[[nodiscard]] std::span<const SettingSwitch> settingSwitches() noexcept;

struct ShortcutSetting {
    const wchar_t* name;
    Shortcut Settings::* value;
};
[[nodiscard]] std::span<const ShortcutSetting> shortcutSettings() noexcept;
// Which other one is on and has these keys, or nothing. Two can't have the same.
[[nodiscard]] Shortcut Settings::* otherWithSameKeys(const Settings& settings, Shortcut Settings::* one,
                                                     const Shortcut& keys) noexcept;

// How wide the line around a pin can be, from none to thick, and its colors.
[[nodiscard]] std::span<const int> pinBorders() noexcept;
[[nodiscard]] std::span<const int> pinBorderColors() noexcept;

// The rates that fit GIF's hundredths of a second evenly.
[[nodiscard]] std::span<const int> gifRates() noexcept;
// How often in a second the numbers on the recording bar can change.
[[nodiscard]] std::span<const int> gifUpdateRates() noexcept;

enum class Look { LikeWindows, WithExtras, Custom };
// Everything that a look is about, and nothing else.
void copyExtras(Settings& to, const Settings& from) noexcept;

// Worked out from the switches and never stored, so the two can't disagree.
[[nodiscard]] Look lookOf(const Settings& settings) noexcept;
// Sets every switch that belongs to the look and nothing else. Where snips go is no setting,
// so a look can't change it.
void applyLook(Settings& settings, Look look) noexcept;
// Back to the values of a new install, but never away from Like Windows.
void resetPage(Settings& settings, SettingsPage page) noexcept;

// Values by name, as they are stored. Missing or senseless ones are read as those of a new
// install, so any older or newer version can read them.
using ReadValue = std::function<std::optional<std::uint32_t>(const wchar_t* name)>;
using WriteValue = std::function<void(const wchar_t* name, std::uint32_t value)>;
[[nodiscard]] Settings loadSettings(const ReadValue& read);
// Fills in what an earlier version stored under another name, or didn't have to store. `isNew` if none
// was ever here.
void bringUpToDate(bool isNew, const ReadValue& read, const WriteValue& write);
// Writes only what differs from `before`.
void saveSettings(const Settings& settings, const Settings& before, const WriteValue& write);

// Kept apart from Settings, because no look and no reset may touch it.
struct FolderSettings {
    static constexpr std::size_t Most = 9;
    std::array<std::wstring, Most> numbered;  // the paths behind 1 to 9; empty if there is none
    std::wstring chosen;                      // empty means the clipboard only
    std::wstring lastUsed;
    std::wstring other;  // the last one in use that has no number, such as one from File Explorer

    // Gives it the lowest number that is free. False if it has one, or all are taken.
    bool add(const std::wstring& path);
    [[nodiscard]] bool hasNumber(const std::wstring& path) const;

    friend bool operator==(const FolderSettings&, const FolderSettings&) = default;
};

}  // namespace snip
