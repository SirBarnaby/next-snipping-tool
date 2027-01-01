#include "core/TrayMenu.h"

#include "core/Settings.h"
#include "text/Text.h"

#include <utility>

namespace snip {

std::vector<TrayItem> trayMenu(const TrayState& state) {
    using Do = TrayItem::Do;
    std::vector<TrayItem> items = state.recorder;
    const auto add = [&](Do what, std::wstring words, bool startsGroup = false) -> TrayItem& {
        // The first line of a menu has nothing to be parted from.
        return items.emplace_back(
            TrayItem{.what = what, .words = std::move(words), .startsGroup = startsGroup && !items.empty()});
    };
    if (state.waiting > 0) {
        add(Do::ShowWaiting, countedText(state.waiting, Text::WaitingOne, Text::WaitingOther), true);
    }
    add(Do::NewSnip, std::wstring(text(Text::NewSnip)) + (state.newSnipKeys.empty() ? L"" : L"\t" + state.newSnipKeys), true);

    add(Do::ClipboardOnly, std::wstring(text(Text::ClipboardOnly)), true).isChosen = !state.chosen;
    for (const TrayState::NumberedFolder& folder : state.folders) {
        TrayItem& item = add(Do::Folder, folder.name);
        item.number = folder.number;
        item.isChosen = state.chosen && state.chosenNumber == folder.number;
    }
    if (state.chosen && !state.chosenNumber) {
        // In use, but without a number. The menu must still say where snips go.
        add(Do::Folder, *state.chosen).isChosen = true;
    }
    if (state.other) {
        add(Do::Folder, *state.other);
    }
    add(Do::ChooseFolder, std::wstring(text(Text::ChooseFolderMenu)));

    if (!state.recent.empty()) {
        add(Do::Recent, std::wstring(text(Text::RecentSnips)), true);
        for (const RecentLine& line : state.recent) {
            TrayItem& item = add(Do::Recent, line.words);
            item.number = static_cast<int>(line.snip);
            item.isInside = true;
            item.picture = line.picture;
        }
    }
    add(Do::Settings, std::wstring(text(Text::Settings)), state.recent.empty());
    add(Do::Exit, std::wstring(text(Text::Exit)));
    return items;
}

std::wstring trayTip(const TrayState& state) {
    std::wstring tip(text(Text::AppName));
    if (!state.recorder.empty()) {
        tip += L"\n" + std::wstring(text(Text::RecordingGif));
    }
    if (state.chosen) {
        tip += L"\n" + text(Text::SavingTo, {*state.chosen});
    }
    if (state.waiting > 0) {
        tip += L"\n" + countedText(state.waiting, Text::WaitingOne, Text::WaitingOther);
    }
    return tip;
}

bool showsTrayIcon(const Settings& settings, const TrayState& state) noexcept {
    return settings.trayIcon || state.waiting > 0 || !state.recorder.empty();
}

}  // namespace snip
