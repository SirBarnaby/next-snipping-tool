#include "core/PreviewMenu.h"

#include "core/Settings.h"
#include "text/Text.h"

namespace snip {

std::vector<PreviewItem> previewMenu(bool hasSnip, bool isSaved, bool canRead) {
    using Do = PreviewItem::Do;
    std::vector<PreviewItem> items;
    const auto add = [&](Do what, Text words) { items.push_back({.what = what, .words = std::wstring(text(words))}); };
    if (hasSnip && isSaved) {
        add(Do::OpenFolder, Text::OpenFolder);
    }
    if (hasSnip) {
        add(Do::Copy, Text::Copy);
    }
    if (hasSnip && canRead) {
        add(Do::CopyText, Text::CopyText);
    }
    if (hasSnip && isSaved) {
        add(Do::Delete, Text::Delete);
    }
    add(Do::Settings, Text::Settings);
    items.back().startsGroup = items.size() > 1;
    return items;
}

std::wstring borderName(int width) {
    return std::wstring(text(width == 0 ? Text::NoBorder : width == 1 ? Text::ThinBorder : width == 2 ? Text::MediumBorder : Text::ThickBorder));
}

std::vector<PinItem> pinMenu(const PinFacts& facts) {
    using Do = PinItem::Do;
    std::vector<PinItem> items;
    const auto add = [&](Do what, Text words) -> PinItem& {
        return items.emplace_back(PinItem{.what = what, .words = std::wstring(text(words))});
    };
    if (facts.isPlaying) {
        *facts.isPlaying ? add(Do::Pause, Text::Pause) : add(Do::Play, Text::Play);
    }
    add(Do::Copy, Text::Copy);
    if (!facts.isPlaying) {
        add(Do::Draw, Text::Draw);
    } else if (facts.canEdit) {
        add(Do::Edit, Text::EditGif);
    }
    if (!facts.isActualSize) {
        add(Do::ActualSize, Text::ActualSize);
    }
    if (facts.canHaveBorder) {
        add(Do::Border, Text::PinBorder).startsGroup = true;
        for (const int width : pinBorders()) {
            items.push_back({.what = Do::Border, .words = borderName(width), .number = width, .isChosen = facts.frame.border == width, .isInside = true});
        }
    }
    PinItem& shadow = add(Do::Shadow, Text::PinShadow);
    shadow.isChosen = facts.frame.hasShadow;
    shadow.startsGroup = !facts.canHaveBorder;
    add(Do::Close, Text::Close).startsGroup = true;
    if (facts.pins > 1) {
        add(Do::CloseAll, Text::CloseAllPins);
    }
    return items;
}

}  // namespace snip
