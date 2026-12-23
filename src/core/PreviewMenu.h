#pragma once

#include <string>
#include <vector>

namespace snip {

// One line of the menu that a click with the right button opens on the preview.
struct PreviewItem {
    enum class Do { OpenFolder, Copy, Delete, Settings };
    Do what{};
    std::wstring words;
    bool isChosen = false;
    bool startsGroup = false;

    friend bool operator==(const PreviewItem&, const PreviewItem&) = default;
};

// `hasSnip` is false for a card that is about something else. Only what was saved has a folder to
// open and a file to delete.
[[nodiscard]] std::vector<PreviewItem> previewMenu(bool hasSnip, bool isSaved);

}  // namespace snip
