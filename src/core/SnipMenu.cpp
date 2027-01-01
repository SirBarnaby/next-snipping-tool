#include "core/SnipMenu.h"

#include "core/Settings.h"
#include "text/Text.h"

#include <algorithm>
#include <utility>

namespace snip {

namespace {

using Do = SnipItem::Do;

// Puts lines one below the other, with a line between two groups that both have something.
class Lines {
public:
    void startGroup() noexcept { isNewGroup_ = !items.empty(); }

    SnipItem& add(Do what, std::wstring words, const std::wstring& keys = {}) {
        return items.emplace_back(SnipItem{.what = what,
                                           .words = std::move(words) + (keys.empty() ? L"" : L"\t" + keys),
                                           .startsGroup = std::exchange(isNewGroup_, false)});
    }
    SnipItem& add(Do what, Text words, const std::wstring& keys = {}) { return add(what, std::wstring(text(words)), keys); }
    // One that Ctrl and a letter do as well, if this is the menu of a pin.
    SnipItem& addWithCtrl(bool isOnPin, Do what, Text words, char key, bool isWithShift = false) {
        const std::wstring letter(1, static_cast<wchar_t>(key));
        SnipItem& item = add(what, words, isOnPin ? text(Text::CtrlKey, {isWithShift ? text(Text::ShiftKey, {letter}) : letter}) : L"");
        item.key = isOnPin ? static_cast<std::uint8_t>(key) : std::uint8_t{0};
        item.isWithShift = isOnPin && isWithShift;
        return item;
    }

    std::vector<SnipItem> items;

private:
    bool isNewGroup_ = false;
};

void addSaving(Lines& lines, const SnipFacts& facts) {
    const bool isOnPin = facts.pin.has_value();
    const bool savesWithCtrl = isOnPin && facts.isFolderChosen;
    if (facts.savesTo) {
        SnipItem& item = lines.add(Do::Save, text(Text::SaveTo, {*facts.savesTo}), savesWithCtrl ? text(Text::CtrlKey, {L"S"}) : facts.saveKeys);
        item.key = savesWithCtrl ? std::uint8_t{'S'} : std::uint8_t{0};
    }
    if (facts.isFinishing) {
        return;
    }
    lines.addWithCtrl(isOnPin, Do::SaveAs, Text::SaveAs, 'S', !facts.savesTo || savesWithCtrl);
    if (facts.isSaved) {
        // Without a folder in the list, its line opens Windows' own window for that.
        lines.add(Do::Move, Text::MoveElsewhere);
        for (std::size_t i = 0; i < facts.folders.size(); ++i) {
            SnipItem& folder = lines.add(Do::Move, facts.folders[i]);
            folder.number = static_cast<int>(i);
            folder.isInside = true;
        }
        if (!facts.folders.empty()) {
            SnipItem& other = lines.add(Do::Move, Text::ChooseFolderMenu);
            other.number = static_cast<int>(facts.folders.size());
            other.startsGroup = other.isInside = true;
        }
        lines.add(Do::OpenFolder, Text::OpenFolder);
    }
}

void addGiving(Lines& lines, const SnipFacts& facts) {
    lines.add(Do::Share, Text::Share);
    if (!facts.isGif) {
        lines.addWithCtrl(facts.pin.has_value(), Do::Print, Text::Print, 'P');
    }
    lines.add(Do::OpenWith, Text::OpenWith);
}

void addLook(Lines& lines, const SnipFacts::Pin& pin) {
    if (!pin.isActualSize) {
        lines.addWithCtrl(true, Do::ActualSize, Text::ActualSize, '0');
    }
    if (pin.canHaveBorder) {
        lines.add(Do::Border, Text::PinBorder);
        for (const int width : pinBorders()) {
            SnipItem& border = lines.add(Do::Border, borderName(width));
            border.number = width;
            border.isChosen = pin.frame.border == width;
            border.isInside = true;
        }
    }
    lines.add(Do::Shadow, Text::PinShadow).isChosen = pin.frame.hasShadow;
}

}  // namespace

std::wstring borderName(int width) {
    return std::wstring(text(width == 0 ? Text::NoBorder : width == 1 ? Text::ThinBorder : Text::ThickBorder));
}

std::vector<SnipItem> snipMenu(const SnipFacts& facts) {
    Lines lines;
    if (facts.isThere) {
        if (facts.isPlaying) {
            lines.add(*facts.isPlaying ? Do::Pause : Do::Play, *facts.isPlaying ? Text::Pause : Text::Play, std::wstring(text(Text::SpaceKey)));
        }
        lines.startGroup();
        lines.addWithCtrl(facts.pin.has_value(), Do::Copy, Text::Copy, 'C');
        if (facts.canRead && !facts.isGif) {
            lines.add(Do::CopyText, Text::CopyText);
        }
        if (!facts.pin) {
            lines.add(Do::Pin, Text::Pin, facts.pinKeys);
        }
        if (!facts.isGif) {
            lines.add(Do::Draw, Text::Draw);
        } else if (facts.canEdit) {
            lines.add(Do::Edit, Text::EditGif);
        }
        lines.startGroup();
        addSaving(lines, facts);
        lines.startGroup();
        if (!facts.isFinishing) {
            addGiving(lines, facts);
        }
        lines.startGroup();
        if (facts.isSaved) {
            lines.add(Do::Delete, Text::Delete);
        }
        lines.startGroup();
        if (facts.pin) {
            addLook(lines, *facts.pin);
        }
    }
    lines.startGroup();
    lines.add(Do::Settings, Text::Settings);
    if (facts.pin) {
        lines.startGroup();
        lines.add(Do::Close, Text::Close, std::wstring(text(Text::EscKey)));
        if (facts.pin->pins > 1) {
            lines.add(Do::CloseAll, Text::CloseAllPins);
        }
    }
    return std::move(lines.items);
}

std::optional<SnipItem> itemFor(const std::vector<SnipItem>& menu, std::uint8_t key, bool isShift) {
    const auto found = std::ranges::find_if(menu, [&](const SnipItem& item) {
        // "Save as" has Shift in every window, also where it gets by without it.
        return item.key == key && key != 0 && (item.isWithShift == isShift || (item.what == Do::SaveAs && isShift));
    });
    return found == menu.end() ? std::nullopt : std::optional(*found);
}

}  // namespace snip
