#pragma once

#include "core/Settings.h"
#include "win/Handle.h"

#include <windows.h>

#include <memory>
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

    // Set when anything here changes, also from another process. Call listenAgain() after each
    // time and before loading, so that no change slips through in between.
    [[nodiscard]] HANDLE changed() const noexcept { return changed_.get(); }
    void listenAgain() const;

private:
    struct KeyCloser {
        using pointer = HKEY;
        void operator()(HKEY key) const noexcept { RegCloseKey(key); }
    };
    using Key = std::unique_ptr<HKEY, KeyCloser>;

    [[nodiscard]] static Key open(HKEY parent, const std::wstring& place);
    [[nodiscard]] std::wstring readPath(const wchar_t* name) const;

    Key settings_;
    Key folders_;
    Handle changed_;
};

}  // namespace snip
