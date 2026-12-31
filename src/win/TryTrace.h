#pragma once

#include <windows.h>

#include <cstdio>
#include <share.h>

// Only to look for a fault: one line for each thing that happens, from all processes, in one file.
namespace snip {

inline void tryTrace(const char* what, long long a = 0, long long b = 0) noexcept {
    wchar_t folder[MAX_PATH]{};
    GetTempPathW(MAX_PATH, folder);
    wchar_t path[MAX_PATH + 32]{};
    _snwprintf_s(path, _TRUNCATE, L"%lssnip-trace.txt", folder);
    if (FILE* const file = _wfsopen(path, L"ab", _SH_DENYNO)) {
        char line[256]{};
        const int length = _snprintf_s(line, _TRUNCATE, "%llu %lu %s %lld %lld\n", GetTickCount64(), GetCurrentProcessId(), what, a, b);
        fwrite(line, 1, static_cast<std::size_t>(length > 0 ? length : 0), file);
        fclose(file);
    }
}

}  // namespace snip
