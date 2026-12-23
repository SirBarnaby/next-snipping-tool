#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

// What several tests on Windows need: patience, places of their own, and themselves once more.
namespace snip::test {

// Until something holds. `meanwhile` is done in between, and may say that there is no point in
// going on. False if it doesn't hold in time, which is long, because the PC may be busy. It costs
// nothing if all is well.
inline constexpr DWORD Patience = 60000;
template <typename Holds, typename Meanwhile>
bool waitFor(Holds holds, Meanwhile meanwhile, DWORD longestMs = Patience) {
    const ULONGLONG end = GetTickCount64() + longestMs;
    while (!holds()) {
        if (GetTickCount64() > end || !meanwhile()) {
            return holds();
        }
    }
    return true;
}

// For `meanwhile`: this thread has windows, or it has none.
inline bool handleMessages() {
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageW(&message);
    }
    return true;
}
inline bool sleepBriefly() {
    Sleep(5);
    return true;
}

// No other test has this name, also none that runs at the same time.
inline std::wstring ownName(const std::wstring& what = {}) {
    return L"SnippingTest" + std::to_wstring(GetCurrentProcessId()) + what;
}

// A folder under the user's temporary files, which goes with the test.
class OwnFolder {
public:
    explicit OwnFolder(const std::wstring& what = {}) : path_(std::filesystem::temp_directory_path() / ownName(what)) {
        clear();  // a test that crashed may have left one, and Windows gives numbers of processes again
        std::filesystem::create_directories(path_);
    }
    ~OwnFolder() { clear(); }
    OwnFolder(const OwnFolder&) = delete;
    OwnFolder& operator=(const OwnFolder&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }
    [[nodiscard]] std::filesystem::path operator/(const std::filesystem::path& name) const { return path_ / name; }

private:
    void clear() const {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    std::filesystem::path path_;
};

// A place in the user's registry, which goes with the test.
class OwnKey {
public:
    explicit OwnKey(const std::wstring& what = {}) : name_(L"Software\\" + ownName(what)) { clear(); }
    ~OwnKey() { clear(); }
    OwnKey(const OwnKey&) = delete;
    OwnKey& operator=(const OwnKey&) = delete;

    [[nodiscard]] const std::wstring& name() const noexcept { return name_; }

private:
    void clear() const { RegDeleteTreeW(HKEY_CURRENT_USER, name_.c_str()); }

    std::wstring name_;
};

// All that is in a file, without being in the way of whoever replaces or deletes it meanwhile. Empty
// if there is none.
inline std::vector<std::byte> contentsOf(const std::filesystem::path& path) {
    const Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    LARGE_INTEGER size{};
    if (!file || file.get() == INVALID_HANDLE_VALUE || !GetFileSizeEx(file.get(), &size)) {
        return {};
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size.QuadPart));
    DWORD read = 0;
    if (!ReadFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr)) {
        read = 0;
    }
    bytes.resize(read);
    return bytes;
}

inline std::wstring thisProgram() {
    wchar_t name[1024]{};
    GetModuleFileNameW(nullptr, name, static_cast<DWORD>(std::size(name)));
    return name;
}

// The test program once more, with these words. Null if it can't be started. With 0 instead of the
// flag it writes where this one does.
inline Handle startAgain(const std::wstring& program, const std::wstring& words, DWORD flags = CREATE_NO_WINDOW) {
    std::wstring line = L"\"" + program + L"\" " + words;
    STARTUPINFOW how{};
    how.cb = sizeof how;
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr, &how, &started)) {
        return nullptr;
    }
    CloseHandle(started.hThread);
    return Handle(started.hProcess);
}

// Whatever this test starts ends with it, also if it fails.
inline bool endAllWithThis() {
    // Never closed here, because closing it would also end this test, before it can say how it
    // went. Windows closes it after the test has ended.
    HANDLE const job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    return SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits) &&
           AssignProcessToJobObject(job, GetCurrentProcess());
}

inline DWORD exitCodeOf(const Handle& process) {
    DWORD code = STILL_ACTIVE;
    GetExitCodeProcess(process.get(), &code);
    return code;
}

}  // namespace snip::test
