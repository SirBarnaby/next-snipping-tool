#pragma once

#include "core/Settings.h"
#include "win/Registry.h"

#include <string>

namespace snip {

// Settings in the user's own part of the registry, each under its own name. A crash can't leave
// half a file behind, and the app hears of a change made in the settings window without asking.
class SettingsStore {
public:
    explicit SettingsStore(const std::wstring& place = L"Software\\Snipping");

    [[nodiscard]] Settings load() const;
    void save(const Settings& settings, const Settings& before) const;

    [[nodiscard]] FolderSettings loadFolders() const;
    void saveFolders(const FolderSettings& folders, const FolderSettings& before) const;

    // Tells when anything here changes, also from another process.
    [[nodiscard]] RegistryWatch& watch() noexcept { return watch_; }

private:
    [[nodiscard]] std::wstring readPath(const wchar_t* name) const;

    RegistryKey settings_;
    RegistryKey folders_;
    RegistryWatch watch_;
};

}  // namespace snip
