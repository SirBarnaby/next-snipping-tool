#pragma once

#include <windows.h>

#include <cstdio>
#include <optional>
#include <string>
#include <thread>

// Runs a test program with a clipboard of its own, so that it never touches the one of the
// desktop in use. A clipboard belongs to a window station. This makes one without a name, which
// needs no special rights, and starts the program once more inside it. Moving a running program
// there isn't safe, because threads that are made later go back to the old desktop.
namespace snip::test {

inline constexpr DWORD LongestRunMs = 50000;
inline constexpr int Skipped = 77;  // ctest shows such a test as skipped, not as passed

inline std::wstring nameOf(HANDLE stationOrDesktop) {
    wchar_t name[128]{};
    DWORD size = 0;
    GetUserObjectInformationW(stationOrDesktop, UOI_NAME, name, sizeof name, &size);
    return name;
}

// Whether this thread and any new one are away from the desktop in use.
inline bool isApart() {
    const auto isHere = [] {
        (void)GetDesktopWindow();  // from the first such call on a thread belongs to a desktop
        const std::wstring station = nameOf(GetProcessWindowStation());
        return !station.empty() && _wcsicmp(station.c_str(), L"WinSta0") != 0 &&
               nameOf(GetThreadDesktop(GetCurrentThreadId())) == L"SnippingTest";
    };
    bool isThereToo = false;
    std::thread([&] { isThereToo = isHere(); }).join();
    return isHere() && isThereToo;
}

// Call it first in main(). In the program as it was started this returns the result of the run
// inside the station. In there it returns nothing, and the tests can begin.
inline std::optional<int> runApart() {
    constexpr wchar_t Inside[] = L"SNIPPING_TEST_INSIDE";
    if (GetEnvironmentVariableW(Inside, nullptr, 0) != 0) {
        if (!isApart()) {
            std::fputs("still at the clipboard of the desktop in use, so nothing is tested\n", stderr);
            return 1;
        }
        if (!OpenClipboard(nullptr)) {
            std::printf("NOT TESTED: Windows opens no clipboard now (error %lu), as while the PC is locked\n", GetLastError());
            return Skipped;
        }
        CloseClipboard();
        return std::nullopt;
    }
    HWINSTA users = GetProcessWindowStation();
    const DWORD changes = GetClipboardSequenceNumber();  // only a count. It says nothing of what is there
    HWINSTA own = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
    if (!own || !SetProcessWindowStation(own)) {
        std::fprintf(stderr, "no window station of our own: error %lu\n", GetLastError());
        return 1;
    }
    HDESK desktop = CreateDesktopW(L"SnippingTest", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    std::wstring place = nameOf(own) + L"\\SnippingTest";
    SetProcessWindowStation(users);
    if (!desktop) {
        std::fprintf(stderr, "no desktop of our own: error %lu\n", GetLastError());
        return 1;
    }

    SetEnvironmentVariableW(Inside, L"1");
    STARTUPINFOW start{};
    start.cb = sizeof start;
    start.lpDesktop = place.data();
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    std::wstring command = GetCommandLineW();
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &start,
                        &process)) {
        std::fprintf(stderr, "could not start inside: error %lu\n", GetLastError());
        return 1;
    }
    CloseHandle(process.hThread);
    DWORD code = 1;
    if (WaitForSingleObject(process.hProcess, LongestRunMs) == WAIT_TIMEOUT) {
        std::fputs("took too long and was ended\n", stderr);
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, 5000);
    }
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    std::printf("changes to the clipboard in use meanwhile: %lu\n", GetClipboardSequenceNumber() - changes);
    return static_cast<int>(code);
}

}  // namespace snip::test
