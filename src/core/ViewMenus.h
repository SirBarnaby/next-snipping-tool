#pragma once

#include "core/TrayMenu.h"

#include <string>
#include <vector>

namespace snip {

// One line of a menu that opens from the toolbar while an area is chosen.
struct ViewItem {
    enum class Do {
        ClipboardOnly,
        Folder,          // `number` is 1 to 9
        ExplorerFolder,  // the one that is open in File Explorer
        ChooseFolder,
        SnipLater,  // in `number` seconds
        Settings,
    };
    Do what{};
    std::wstring words;  // after a tab stands the key that does the same without the menu
    int number = 0;
    bool isChosen = false;
    bool startsGroup = false;

    friend bool operator==(const ViewItem&, const ViewItem&) = default;
};

[[nodiscard]] std::vector<ViewItem> folderMenu(const TrayState& state);
[[nodiscard]] std::vector<ViewItem> delayMenu();
[[nodiscard]] std::vector<ViewItem> toolbarMenu();

}  // namespace snip
