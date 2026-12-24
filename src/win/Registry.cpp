#include "win/Registry.h"

#include <system_error>
#include <utility>

namespace snip {

namespace {

// The place itself or, if it isn't there yet, the nearest one above it. Returns whether it is
// the place itself.
std::pair<RegistryKey, bool> openNearest(std::wstring place) {
    for (bool exact = true;; exact = false) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, place.c_str(), 0, KEY_NOTIFY, &key) == ERROR_SUCCESS) {
            return {RegistryKey(key), exact};
        }
        const std::size_t end = place.rfind(L'\\');
        if (end == std::wstring::npos) {
            return {};
        }
        place.resize(end);
    }
}

}  // namespace

void requireSuccess(LSTATUS status, const char* what) {
    if (status != ERROR_SUCCESS) {
        throw std::system_error(static_cast<int>(status), std::system_category(), what);
    }
}

std::optional<std::uint32_t> readNumber(HKEY key, const wchar_t* place, const wchar_t* name) noexcept {
    DWORD value = 0;
    DWORD size = sizeof value;
    const LSTATUS status = RegGetValueW(key, place, name, RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS ? std::optional<std::uint32_t>(value) : std::nullopt;
}

std::wstring readWords(HKEY key, const wchar_t* place, const wchar_t* name) {
    std::wstring words;
    DWORD size = 0;
    // Asks for the size first, and again if the words have grown in between.
    LSTATUS status = RegGetValueW(key, place, name, RRF_RT_REG_SZ, nullptr, nullptr, &size);
    while (status == ERROR_SUCCESS || status == ERROR_MORE_DATA) {
        words.resize(size / sizeof(wchar_t));
        status = RegGetValueW(key, place, name, RRF_RT_REG_SZ, nullptr, words.data(), &size);
        if (status == ERROR_SUCCESS) {
            words.resize(size / sizeof(wchar_t) - 1);  // without the null at the end
            return words;
        }
    }
    return {};
}

void writeNumber(HKEY key, const wchar_t* place, const wchar_t* name, std::uint32_t value) {
    requireSuccess(RegSetKeyValueW(key, place, name, REG_DWORD, &value, sizeof value), "writing to the registry");
}

void writeWords(HKEY key, const wchar_t* place, const wchar_t* name, const std::wstring& words) {
    const auto size = static_cast<DWORD>((words.size() + 1) * sizeof(wchar_t));
    requireSuccess(RegSetKeyValueW(key, place, name, REG_SZ, words.c_str(), size), "writing to the registry");
}

RegistryWatch::RegistryWatch(std::vector<std::wstring> places)
    : places_(std::move(places)), changed_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
    if (!changed_) {
        throwLastError("CreateEvent");
    }
    listenAgain();
}

void RegistryWatch::listenAgain() {
    // Closing the old ones sets the event, so that comes before it is reset. And each key tells of one
    // change only, so nothing may be reset once the new ones listen, or that one would be lost, and all
    // that come after it.
    keys_.clear();
    ResetEvent(changed_.get());
    for (const std::wstring& place : places_) {
        auto [key, exact] = openNearest(place);
        if (key) {
            // Above a place that isn't there, only new places matter.
            requireSuccess(RegNotifyChangeKeyValue(key.get(), exact,
                                                   (exact ? REG_NOTIFY_CHANGE_LAST_SET : 0) | REG_NOTIFY_CHANGE_NAME |
                                                       REG_NOTIFY_THREAD_AGNOSTIC,
                                                   changed_.get(), TRUE),
                           "RegNotifyChangeKeyValue");
            keys_.push_back(std::move(key));
        }
    }
}

}  // namespace snip
