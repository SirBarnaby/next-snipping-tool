#include "core/ViewMenus.h"

#include "text/Text.h"

#include <utility>

namespace snip {

std::vector<ViewItem> folderMenu(const TrayState& state, bool isFolderOpen) {
    using Do = ViewItem::Do;
    std::vector<ViewItem> items;
    const auto add = [&](Do what, std::wstring words, const std::wstring& key = {}) -> ViewItem& {
        return items.emplace_back(ViewItem{.what = what, .words = std::move(words) + (key.empty() ? L"" : L"\t" + key)});
    };
    add(Do::ClipboardOnly, std::wstring(text(Text::ClipboardOnly)), L"0").isChosen = !state.chosen;
    const auto addFolder = [&](const std::wstring& name, const std::wstring& key = {}) -> ViewItem& {
        const bool isFirst = items.size() == 1;
        ViewItem& item = add(Do::Folder, name, key);
        item.startsGroup = isFirst;
        return item;
    };
    for (const TrayState::NumberedFolder& folder : state.folders) {
        ViewItem& item = addFolder(folder.name, std::to_wstring(folder.number));
        item.number = folder.number;
        item.isChosen = state.chosen && state.chosenNumber == folder.number;
    }
    if (state.chosen && !state.chosenNumber) {
        // In use, but without a number. The menu must still say where snips go.
        addFolder(*state.chosen).isChosen = true;
    }
    if (state.lastUsed) {
        addFolder(*state.lastUsed);
    }
    if (isFolderOpen) {
        add(Do::ExplorerFolder, std::wstring(text(Text::ExplorerFolder)), L"E").startsGroup = true;
    }
    add(Do::ChooseFolder, std::wstring(text(Text::ChooseFolderMenu))).startsGroup = !isFolderOpen;
    return items;
}

std::vector<ViewItem> delayMenu(bool isForGif) {
    std::vector<ViewItem> items;
    for (const int seconds : {3, 5, 10}) {
        items.push_back({.what = ViewItem::Do::SnipLater,
                         .words = text(isForGif ? Text::ChooseAreaLater : Text::SnipLater, {std::to_wstring(seconds)}),
                         .number = seconds});
    }
    return items;
}

std::vector<ViewItem> toolbarMenu(const std::vector<RecentLine>& recent) {
    using Do = ViewItem::Do;
    std::vector<ViewItem> items;
    if (!recent.empty()) {
        items.push_back({.what = Do::Recent, .words = std::wstring(text(Text::RecentSnips))});
    }
    for (const RecentLine& line : recent) {
        items.push_back({.what = Do::Recent, .words = line.words, .number = static_cast<int>(line.snip), .isInside = true, .picture = line.picture});
    }
    items.push_back({.what = Do::Settings, .words = std::wstring(text(Text::Settings))});
    return items;
}

}  // namespace snip
