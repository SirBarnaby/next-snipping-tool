#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip {

using RegistryKey = Owned<HKEY, RegCloseKey>;

// Registry functions return their error instead of setting the last one.
void requireSuccess(LSTATUS status, const char* what);

// All of these take null for a place that is the key itself. Nothing, or no words, if there are
// none.
[[nodiscard]] std::optional<std::uint32_t> readNumber(HKEY key, const wchar_t* place, const wchar_t* name) noexcept;
[[nodiscard]] std::wstring readWords(HKEY key, const wchar_t* place, const wchar_t* name);
void writeNumber(HKEY key, const wchar_t* place, const wchar_t* name, std::uint32_t value);
void writeWords(HKEY key, const wchar_t* place, const wchar_t* name, const std::wstring& words);

// A number in the user's own part of the registry.
[[nodiscard]] inline std::optional<std::uint32_t> readUserNumber(const wchar_t* place, const wchar_t* name) noexcept {
    return readNumber(HKEY_CURRENT_USER, place, name);
}
// For what is only remembered, such as the place of a window: nobody has to hear of it if it fails.
inline void keepUserNumber(const wchar_t* place, const wchar_t* name, std::uint32_t value) noexcept {
    RegSetKeyValueW(HKEY_CURRENT_USER, place, name, REG_DWORD, &value, sizeof value);
}

// Tells when anything changes in some places of the user's own part of the registry, also when
// one of them is only made later.
class RegistryWatch {
public:
    explicit RegistryWatch(std::vector<std::wstring> places);

    // Set after a change. Call listenAgain() then, and read afterwards. What changes in between is
    // read then, or sets it once more, or both.
    [[nodiscard]] HANDLE changed() const noexcept { return changed_.get(); }
    void listenAgain();

private:
    std::vector<std::wstring> places_;
    Handle changed_;
    std::vector<RegistryKey> keys_;
};

}  // namespace snip
