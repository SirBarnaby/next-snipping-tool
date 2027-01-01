#include "app/ChoosePlace.h"

#include "app/Shell.h"
#include "core/FileNames.h"
#include "files/Disk.h"
#include "settings/SettingsStore.h"

#include <algorithm>
#include <span>

namespace snip::app {

bool hasFolder(const App::Places& places) { return !SettingsStore(places.registry).loadFolders().chosen.empty(); }

std::optional<std::wstring> choosePlace(const App::Places& places, HWND owner, FileKind kind, const std::wstring& place, const std::wstring& stem,
                                        Offers offers) {
    constexpr PictureFormat All[] = {PictureFormat::Png, PictureFormat::Jpg, PictureFormat::Gif};
    const std::span<const PictureFormat> formats = kind == FileKind::Gif ? std::span(All).last(1) : std::span(All).first(offers == Offers::AllFormats ? 3 : 1);
    // The ending of its file as it is, such as .jpeg, or another file would be offered.
    const auto before = formatOf(place);
    const bool staysSo = before && std::ranges::find(formats, *before) != formats.end();
    const std::wstring name = stem + (staysSo ? endingOf(place) : usualEnding(formats.front()));
    const std::wstring last = SettingsStore(places.registry).loadFolders().lastUsed;
    const std::wstring folder = !place.empty() ? folderOf(place) : last.empty() ? places.usualFolder.path : last;
    if (places.isTest) {
        return files::pathIn(folder, name);
    }
    return pickPlace(owner, formats, folder, name, kind == FileKind::Gif && offers == Offers::AllFormats);
}

}  // namespace snip::app
