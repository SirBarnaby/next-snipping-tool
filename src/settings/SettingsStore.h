#pragma once

#include "core/Settings.h"
#include "win/Registry.h"

#include <cstdint>
#include <optional>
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

    // Which hints somebody has seen, as Hints has it. Nothing if that was never stored.
    [[nodiscard]] std::optional<std::uint32_t> loadHints() const;
    void saveHints(std::uint32_t seen) const;

    // The app tells the settings window whether another one has a shortcut that it wants.
    void noteShortcut(Shortcut Settings::* which, bool isOurs) const;
    [[nodiscard]] bool isTaken(Shortcut Settings::* which) const;

    // Tells when anything here changes, also from another process.
    [[nodiscard]] RegistryWatch& watch() noexcept { return watch_; }

private:
    RegistryKey settings_;
    RegistryKey folders_;
    RegistryWatch watch_;
};

}  // namespace snip
