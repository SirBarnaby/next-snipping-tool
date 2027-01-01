#include "app/ChoosePlace.h"

#include "app/Shell.h"
#include "core/FileNames.h"
#include "files/Disk.h"
#include "files/Png.h"
#include "settings/SettingsStore.h"

#include <algorithm>
#include <span>
#include <stdexcept>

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

std::optional<Image> choosePicture(const App::Places& places, HWND owner) {
    if (places.isTest) {
        return std::nullopt;  // nobody is there who could choose
    }
    const auto file = pickPicture(owner, places.usualFolder.path);
    if (!file) {
        return std::nullopt;
    }
    const auto bytes = files::readWhole(*file);
    auto picture = bytes ? files::fromPng(*bytes) : std::nullopt;
    if (!picture) {
        throw std::runtime_error("this is no picture that Windows can read");
    }
    return picture;
}

}  // namespace snip::app
