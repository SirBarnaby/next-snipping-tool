#pragma once

#include "core/RecentSnips.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip {

struct Settings;

// One line of the menu of the icon in the notification area.
struct TrayItem {
    enum class Do {
        Recording,  // one of the recorder's own; `number` says which
        ShowWaiting,
        NewSnip,
        ClipboardOnly,
        Folder,  // `number` is 1 to 9, or 0 for the one without a number
        ChooseFolder,
        Recent,  // `number` is that of the snip. The line that opens the list has none
        Settings,
        Exit,
    };
    Do what{};
    std::wstring words;
    int number = 0;
    bool isChosen = false;
    bool startsGroup = false;  // has a line above it
    bool isInside = false;     // in a menu that the last line without this opens
    std::shared_ptr<const Image> picture;

    friend bool operator==(const TrayItem&, const TrayItem&) = default;
};

struct TrayState {
    struct NumberedFolder {
        int number;
        std::wstring name;
    };

    std::vector<NumberedFolder> folders;
    std::optional<std::wstring> chosen;  // the name of the folder in use, which may have no number
    std::optional<int> chosenNumber;
    std::optional<std::wstring> other;  // the last one without a number, while it isn't in use: the way back to it
    std::size_t waiting = 0;         // snips and GIFs that are not saved yet
    std::wstring newSnipKeys;        // the shortcut for "New snip", if it is on
    std::vector<TrayItem> recorder;  // what the recorder offers while it records. It comes first
    std::vector<RecentLine> recent;  // only for a menu that is about to open
};

[[nodiscard]] std::vector<TrayItem> trayMenu(const TrayState& state);

// What the pointer shows over the icon.
[[nodiscard]] std::wstring trayTip(const TrayState& state);

// With the icon switched off it still shows while something goes on that can only be ended or
// looked after there.
[[nodiscard]] bool showsTrayIcon(const Settings& settings, const TrayState& state) noexcept;

}  // namespace snip
