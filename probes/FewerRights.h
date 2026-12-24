#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <sddl.h>

#include <string>

// Programs with fewer rights than ours, to see how Windows keeps the two apart.
namespace probe {

inline constexpr wchar_t OrdinaryRights[] = L"S-1-16-8192";  // as a person's programs have them
inline constexpr wchar_t LowRights[] = L"S-1-16-4096";       // as the pages of a browser have them

// Null if Windows doesn't let us, and GetLastError() says why.
inline snip::Handle startWithFewerRights(const std::wstring& program, const std::wstring& words, const wchar_t* rights) {
    HANDLE opened = nullptr;
    HANDLE copied = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT, &opened)) {
        return nullptr;
    }
    const snip::Handle own(opened);
    if (!DuplicateTokenEx(own.get(), MAXIMUM_ALLOWED, nullptr, SecurityImpersonation, TokenPrimary, &copied)) {
        return nullptr;
    }
    const snip::Handle fewer(copied);
    PSID level = nullptr;
    if (!ConvertStringSidToSidW(rights, &level)) {
        return nullptr;
    }
    const snip::Owned<PSID, LocalFree> owned(level);
    TOKEN_MANDATORY_LABEL label{.Label = {.Sid = level, .Attributes = SE_GROUP_INTEGRITY}};
    std::wstring line = L"\"" + program + L"\" " + words;
    STARTUPINFOW how{};
    how.cb = sizeof how;
    PROCESS_INFORMATION started{};
    if (!SetTokenInformation(fewer.get(), TokenIntegrityLevel, &label, sizeof label + GetLengthSid(level)) ||
        !CreateProcessAsUserW(fewer.get(), program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &how, &started)) {
        return nullptr;
    }
    CloseHandle(started.hThread);
    return snip::Handle(started.hProcess);
}

}  // namespace probe
