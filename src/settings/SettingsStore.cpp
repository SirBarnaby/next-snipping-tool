#include "settings/SettingsStore.h"

namespace snip {

namespace {

constexpr wchar_t Chosen[] = L"Chosen";
constexpr wchar_t LastUsed[] = L"LastUsed";
constexpr wchar_t ShortcutTaken[] = L"SaveShortcutTaken";
constexpr wchar_t Custom[] = L"Custom";

RegistryKey open(HKEY parent, const std::wstring& place) {
    HKEY key = nullptr;
    requireSuccess(RegCreateKeyExW(parent, place.c_str(), 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &key, nullptr),
                   "RegCreateKeyEx");
    return RegistryKey(key);
}

// 1 to 9, as on the keys. A folder keeps its number when another one is removed.
std::wstring numberName(std::size_t place) {
    return std::to_wstring(place + 1);
}

Settings loadFrom(HKEY key) {
    return loadSettings([key](const wchar_t* name) { return readNumber(key, nullptr, name); });
}

void saveTo(HKEY key, const Settings& settings, const Settings& before) {
    saveSettings(settings, before, [key](const wchar_t* name, std::uint32_t value) { writeNumber(key, nullptr, name, value); });
}

}  // namespace

SettingsStore::SettingsStore(const std::wstring& place)
    : settings_(open(HKEY_CURRENT_USER, place)), folders_(open(settings_.get(), L"Folders")), watch_({place}) {}

Settings SettingsStore::load() const {
    return loadFrom(settings_.get());
}

void SettingsStore::save(const Settings& settings, const Settings& before) const {
    saveTo(settings_.get(), settings, before);
}

Settings SettingsStore::loadLastCustom() const {
    return loadFrom(open(settings_.get(), Custom).get());
}

void SettingsStore::keepLastCustom(const Settings& settings) const {
    const RegistryKey custom = open(settings_.get(), Custom);
    saveTo(custom.get(), settings, loadFrom(custom.get()));
}

void SettingsStore::noteSaveShortcut(bool isOurs) const {
    if (isSaveShortcutTaken() == isOurs) {
        writeNumber(settings_.get(), nullptr, ShortcutTaken, isOurs ? 0 : 1);
    }
}

bool SettingsStore::isSaveShortcutTaken() const {
    return readNumber(settings_.get(), nullptr, ShortcutTaken).value_or(0) != 0;
}

FolderSettings SettingsStore::loadFolders() const {
    FolderSettings folders;
    for (std::size_t i = 0; i < FolderSettings::Most; ++i) {
        folders.numbered[i] = readWords(folders_.get(), nullptr, numberName(i).c_str());
    }
    folders.chosen = readWords(folders_.get(), nullptr, Chosen);
    folders.lastUsed = readWords(folders_.get(), nullptr, LastUsed);
    return folders;
}

void SettingsStore::saveFolders(const FolderSettings& folders, const FolderSettings& before) const {
    const auto write = [this](const wchar_t* name, const std::wstring& path, const std::wstring& old) {
        if (path != old) {
            writeWords(folders_.get(), nullptr, name, path);
        }
    };
    for (std::size_t i = 0; i < FolderSettings::Most; ++i) {
        write(numberName(i).c_str(), folders.numbered[i], before.numbered[i]);
    }
    write(Chosen, folders.chosen, before.chosen);
    write(LastUsed, folders.lastUsed, before.lastUsed);
}

}  // namespace snip
