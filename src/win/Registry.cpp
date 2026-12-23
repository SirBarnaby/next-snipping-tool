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

std::optional<std::uint32_t> readUserNumber(const wchar_t* place, const wchar_t* name) noexcept {
    DWORD value = 0;
    DWORD size = sizeof value;
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, place, name, RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS ? std::optional<std::uint32_t>(value) : std::nullopt;
}

RegistryWatch::RegistryWatch(std::vector<std::wstring> places)
    : places_(std::move(places)), changed_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
    if (!changed_) {
        throwLastError("CreateEvent");
    }
    listenAgain();
}

void RegistryWatch::listenAgain() {
    std::vector<RegistryKey> keys;
    for (const std::wstring& place : places_) {
        auto [key, exact] = openNearest(place);
        if (key) {
            // Above a place that isn't there, only new places matter.
            requireSuccess(RegNotifyChangeKeyValue(key.get(), exact,
                                                   (exact ? REG_NOTIFY_CHANGE_LAST_SET : 0) | REG_NOTIFY_CHANGE_NAME |
                                                       REG_NOTIFY_THREAD_AGNOSTIC,
                                                   changed_.get(), TRUE),
                           "RegNotifyChangeKeyValue");
            keys.push_back(std::move(key));
        }
    }
    // Closing the old ones sets the event as well. What changed until here is read afterwards.
    keys_ = std::move(keys);
    ResetEvent(changed_.get());
}

}  // namespace snip
