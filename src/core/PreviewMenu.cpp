#include "core/PreviewMenu.h"

#include "text/Text.h"

namespace snip {

std::vector<PreviewItem> previewMenu(bool hasSnip, bool isSaved) {
    using Do = PreviewItem::Do;
    std::vector<PreviewItem> items;
    const auto add = [&](Do what, Text words) { items.push_back({.what = what, .words = std::wstring(text(words))}); };
    if (hasSnip && isSaved) {
        add(Do::OpenFolder, Text::OpenFolder);
    }
    if (hasSnip) {
        add(Do::Copy, Text::Copy);
    }
    if (hasSnip && isSaved) {
        add(Do::Delete, Text::Delete);
    }
    add(Do::Settings, Text::Settings);
    items.back().startsGroup = items.size() > 1;
    return items;
}

}  // namespace snip
