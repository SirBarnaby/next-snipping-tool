#pragma once

#include "core/TrayMenu.h"

#include <memory>
#include <string>
#include <vector>

namespace snip {

// One line of a menu that opens from the toolbar while an area is chosen.
struct ViewItem {
    enum class Do {
        ClipboardOnly,
        Folder,          // `number` is 1 to 9, or 0 for the last one that was in use
        ExplorerFolder,  // the one that is open in File Explorer
        ChooseFolder,
        SnipLater,  // in `number` seconds, or a GIF
        Recent,     // `number` is that of the snip. The line that opens the list has none
        Settings,
    };
    Do what{};
    std::wstring words;  // after a tab stands the key that does the same without the menu
    int number = 0;
    bool isChosen = false;
    bool startsGroup = false;
    bool isInside = false;  // in a menu that the last line without this opens
    std::shared_ptr<const Image> picture;

    friend bool operator==(const ViewItem&, const ViewItem&) = default;
};

// `isFolderOpen` if File Explorer shows one that snips could go to.
[[nodiscard]] std::vector<ViewItem> folderMenu(const TrayState& state, bool isFolderOpen);
// A GIF doesn't begin when the time is over. There is an area to be chosen first.
[[nodiscard]] std::vector<ViewItem> delayMenu(bool isForGif);
[[nodiscard]] std::vector<ViewItem> toolbarMenu(const std::vector<RecentLine>& recent);

}  // namespace snip
