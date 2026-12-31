#include "app/ChoosePlace.h"

#include "app/Shell.h"
#include "core/FileNames.h"
#include "settings/SettingsStore.h"

namespace snip::app {

bool hasFolder(const App::Places& places) { return !SettingsStore(places.registry).loadFolders().chosen.empty(); }

std::optional<std::wstring> choosePlace(const App::Places& places, HWND owner, FileKind kind, const std::wstring& place, const std::wstring& stem) {
    const std::wstring last = SettingsStore(places.registry).loadFolders().lastUsed;
    const std::wstring folder = !place.empty() ? folderOf(place) : last.empty() ? places.usualFolder.path : last;
    if (places.isTest) {
        return folder + L"\\" + stem + (kind == FileKind::Gif ? L".gif" : L".png");
    }
    return pickPlace(owner, kind, folder, stem);
}

}  // namespace snip::app
