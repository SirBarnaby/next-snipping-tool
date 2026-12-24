#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <cstddef>
#include <optional>

namespace snip {

// How much a program may do, as Windows counts it. An ordinary one has 0x2000, an administrator's 0x3000.
// Nothing if Windows doesn't tell us, which it also does to protect a program that may do more.
[[nodiscard]] inline std::optional<DWORD> rightsOf(HANDLE process) noexcept {
    HANDLE opened = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &opened)) {
        return std::nullopt;
    }
    const Handle token(opened);
    alignas(TOKEN_MANDATORY_LABEL) std::byte label[128]{};
    DWORD size = 0;
    if (!GetTokenInformation(token.get(), TokenIntegrityLevel, label, sizeof label, &size)) {
        return std::nullopt;
    }
    PSID const level = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(label)->Label.Sid;
    return *GetSidSubAuthority(level, static_cast<DWORD>(*GetSidSubAuthorityCount(level) - 1));
}

// Whether the program that a window belongs to may do more than we. Windows then keeps us from hearing the
// keys for as long as it is in front.
[[nodiscard]] inline bool hasMoreRights(HWND window) noexcept {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    const Handle its(process != 0 ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process) : nullptr);
    if (!its) {
        return process != 0 && GetLastError() == ERROR_ACCESS_DENIED;
    }
    const auto theirs = rightsOf(its.get());
    return theirs ? *theirs > rightsOf(GetCurrentProcess()).value_or(*theirs) : GetLastError() == ERROR_ACCESS_DENIED;
}

}  // namespace snip
