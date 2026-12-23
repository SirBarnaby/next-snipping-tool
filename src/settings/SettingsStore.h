#pragma once

#include "core/Settings.h"
#include "win/Registry.h"

#include <string>

namespace snip {

// Settings in the user's own part of the registry, each under its own name. A crash can't leave
// half a file behind, and the app hears of a change made in the settings window without asking.
class SettingsStore {
public:
    // Without a usual place, so that a test can't meet the real settings by a slip.
    explicit SettingsStore(const std::wstring& place);

    [[nodiscard]] Settings load() const;
    void save(const Settings& settings, const Settings& before) const;

    [[nodiscard]] FolderSettings loadFolders() const;
    void saveFolders(const FolderSettings& folders, const FolderSettings& before) const;

    // What Custom was before another look was chosen.
    [[nodiscard]] Settings loadLastCustom() const;
    void keepLastCustom(const Settings& settings) const;

    // The app tells the settings window whether it got the shortcut for saving the last snip.
    void noteSaveShortcut(bool isOurs) const;
    [[nodiscard]] bool isSaveShortcutTaken() const;

    // Tells when anything here changes, also from another process.
    [[nodiscard]] RegistryWatch& watch() noexcept { return watch_; }

private:
    RegistryKey settings_;
    RegistryKey folders_;
    RegistryWatch watch_;
};

}  // namespace snip
