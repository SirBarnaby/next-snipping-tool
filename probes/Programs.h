#pragma once

#include "Report.h"

#include "win/Handle.h"

#include <windows.h>

#include <filesystem>
#include <string>

// Starts programs for a journey, and ends them.
namespace probe {

inline snip::Handle startProgram(const std::filesystem::path& program, const std::wstring& words) {
    std::wstring line = L"\"" + program.wstring() + L"\" " + words;
    STARTUPINFOW how{.cb = sizeof how};
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &started)) {
        throw Missing("a program can't be started");
    }
    CloseHandle(started.hThread);
    return snip::Handle(started.hProcess);
}

// The same program again, to do something else meanwhile.
inline snip::Handle startSelf(const std::wstring& words) {
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    return startProgram(self, words);
}

inline void endProgram(snip::Handle& process) {
    if (process) {
        TerminateProcess(process.get(), 0);
        WaitForSingleObject(process.get(), 5000);
        process.reset();
    }
}

}  // namespace probe
