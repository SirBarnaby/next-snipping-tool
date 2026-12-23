#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip {

struct KeyCloser {
    using pointer = HKEY;
    void operator()(HKEY key) const noexcept { RegCloseKey(key); }
};
using RegistryKey = std::unique_ptr<HKEY, KeyCloser>;

// Registry functions return their error instead of setting the last one.
void requireSuccess(LSTATUS status, const char* what);

// A number in the user's own part of the registry, or nothing if there is none.
[[nodiscard]] std::optional<std::uint32_t> readUserNumber(const wchar_t* place, const wchar_t* name) noexcept;

// Tells when anything changes in some places of the user's own part of the registry, also when
// one of them is only made later.
class RegistryWatch {
public:
    explicit RegistryWatch(std::vector<std::wstring> places);

    // Set after a change. Call listenAgain() then, and read afterwards, so that no change slips
    // through in between.
    [[nodiscard]] HANDLE changed() const noexcept { return changed_.get(); }
    void listenAgain();

private:
    std::vector<std::wstring> places_;
    Handle changed_;
    std::vector<RegistryKey> keys_;
};

}  // namespace snip
