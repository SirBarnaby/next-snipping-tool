#include "settings/SettingsStore.h"

namespace snip {

namespace {

constexpr wchar_t Chosen[] = L"Chosen";
constexpr wchar_t LastUsed[] = L"LastUsed";
constexpr wchar_t ShortcutTaken[] = L"SaveShortcutTaken";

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

}  // namespace

SettingsStore::SettingsStore(const std::wstring& place)
    : settings_(open(HKEY_CURRENT_USER, place)), folders_(open(settings_.get(), L"Folders")), watch_({place}) {}

std::optional<std::uint32_t> SettingsStore::readNumber(const wchar_t* name) const {
    DWORD value = 0;
    DWORD size = sizeof value;
    const LSTATUS status = RegGetValueW(settings_.get(), nullptr, name, RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS ? std::optional<std::uint32_t>(value) : std::nullopt;
}

void SettingsStore::writeNumber(const wchar_t* name, std::uint32_t value) const {
    requireSuccess(RegSetValueExW(settings_.get(), name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof value),
                   "saving a setting");
}

Settings SettingsStore::load() const {
    return loadSettings([this](const wchar_t* name) { return readNumber(name); });
}

void SettingsStore::save(const Settings& settings, const Settings& before) const {
    saveSettings(settings, before, [this](const wchar_t* name, std::uint32_t value) { writeNumber(name, value); });
}

void SettingsStore::noteSaveShortcut(bool isOurs) const {
    if (isSaveShortcutTaken() == isOurs) {
        writeNumber(ShortcutTaken, isOurs ? 0 : 1);
    }
}

bool SettingsStore::isSaveShortcutTaken() const {
    return readNumber(ShortcutTaken).value_or(0) != 0;
}

std::wstring SettingsStore::readPath(const wchar_t* name) const {
    std::wstring path;
    DWORD size = 0;
    // Asks for the size first, and again if the path has grown in between.
    LSTATUS status = RegGetValueW(folders_.get(), nullptr, name, RRF_RT_REG_SZ, nullptr, nullptr, &size);
    while (status == ERROR_SUCCESS || status == ERROR_MORE_DATA) {
        path.resize(size / sizeof(wchar_t));
        status = RegGetValueW(folders_.get(), nullptr, name, RRF_RT_REG_SZ, nullptr, path.data(), &size);
        if (status == ERROR_SUCCESS) {
            path.resize(size / sizeof(wchar_t) - 1);  // without the null at the end
            return path;
        }
    }
    return {};
}

FolderSettings SettingsStore::loadFolders() const {
    FolderSettings folders;
    for (std::size_t i = 0; i < FolderSettings::Most; ++i) {
        folders.numbered[i] = readPath(numberName(i).c_str());
    }
    folders.chosen = readPath(Chosen);
    folders.lastUsed = readPath(LastUsed);
    return folders;
}

void SettingsStore::saveFolders(const FolderSettings& folders, const FolderSettings& before) const {
    const auto write = [this](const wchar_t* name, const std::wstring& path, const std::wstring& old) {
        if (path != old) {
            const auto bytes = static_cast<DWORD>((path.size() + 1) * sizeof(wchar_t));
            requireSuccess(RegSetValueExW(folders_.get(), name, 0, REG_SZ, reinterpret_cast<const BYTE*>(path.c_str()),
                                          bytes),
                           "saving a folder");
        }
    };
    for (std::size_t i = 0; i < FolderSettings::Most; ++i) {
        write(numberName(i).c_str(), folders.numbered[i], before.numbered[i]);
    }
    write(Chosen, folders.chosen, before.chosen);
    write(LastUsed, folders.lastUsed, before.lastUsed);
}

}  // namespace snip
