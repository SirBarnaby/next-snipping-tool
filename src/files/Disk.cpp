#include "files/Disk.h"

#include "win/Handle.h"

#include <algorithm>

namespace snip::files {

namespace {

constexpr int MostNames = 10000;

std::uint64_t join(const FILETIME& time) noexcept {
    return static_cast<std::uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
}

bool exists(const std::wstring& path) noexcept {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// A virus scanner, or a program that keeps folders the same on several PCs, has a new file open for
// a moment. `attempt` returns Windows' error, or 0.
template <typename Attempt>
DWORD patiently(Attempt attempt) {
    constexpr int Most = 15;
    constexpr DWORD BetweenMs = 20;
    DWORD error = attempt();
    for (int i = 1; i < Most && (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || error == ERROR_ACCESS_DENIED); ++i) {
        Sleep(BetweenMs);
        error = attempt();
    }
    return error;
}

DWORD setTime(const std::wstring& path, std::uint64_t fileTime) noexcept {
    const Handle file(CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, 0, nullptr));
    if (!file || file.get() == INVALID_HANDLE_VALUE) {
        return GetLastError();
    }
    const FILETIME time{static_cast<DWORD>(fileTime), static_cast<DWORD>(fileTime >> 32)};
    return SetFileTime(file.get(), nullptr, nullptr, &time) ? ERROR_SUCCESS : GetLastError();
}

// Writes beside the place where it belongs, so that taking its name is a single step.
DWORD writeUnfinished(const std::wstring& path, std::span<const std::byte> bytes, std::uint64_t fileTime,
                      const WriteNew& write) {
    DWORD error = write(path, bytes);
    if (error == ERROR_SUCCESS) {
        error = setTime(path, fileTime);
    }
    if (error != ERROR_SUCCESS) {
        DeleteFileW(path.c_str());
    }
    return error;
}

std::wstring unfinishedName(const std::wstring& path) {
    // The number keeps two of our own processes apart.
    return path + L"." + std::to_wstring(GetCurrentProcessId()) + UnfinishedEnding;
}

}  // namespace

Moment Moment::now() noexcept {
    FILETIME time{};
    GetSystemTimePreciseAsFileTime(&time);
    return at(join(time));
}

Moment Moment::at(std::uint64_t fileTime) noexcept {
    const FILETIME time{.dwLowDateTime = static_cast<DWORD>(fileTime), .dwHighDateTime = static_cast<DWORD>(fileTime >> 32)};
    SYSTEMTIME universal{};
    SYSTEMTIME local{};
    FileTimeToSystemTime(&time, &universal);
    SystemTimeToTzSpecificLocalTime(nullptr, &universal, &local);
    return {.fileTime = fileTime,
            .wall = {.year = local.wYear,
                     .month = local.wMonth,
                     .day = local.wDay,
                     .hour = local.wHour,
                     .minute = local.wMinute,
                     .second = local.wSecond}};
}

DWORD writeNew(const std::wstring& path, std::span<const std::byte> bytes) noexcept {
    const Handle file(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file || file.get() == INVALID_HANDLE_VALUE) {
        return GetLastError();
    }
    while (!bytes.empty()) {
        constexpr std::size_t MostAtOnce = 16 << 20;
        DWORD written = 0;
        if (!WriteFile(file.get(), bytes.data(), static_cast<DWORD>(std::min(bytes.size(), MostAtOnce)), &written, nullptr)) {
            return GetLastError();
        }
        if (written == 0) {
            return ERROR_DISK_FULL;
        }
        bytes = bytes.subspan(written);
    }
    return ERROR_SUCCESS;
}

std::optional<std::vector<std::byte>> readWhole(const std::wstring& path) {
    Handle file;
    const DWORD error = patiently([&]() -> DWORD {
        const HANDLE opened = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                          OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (opened == INVALID_HANDLE_VALUE) {
            return GetLastError();
        }
        file.reset(opened);
        return ERROR_SUCCESS;
    });
    LARGE_INTEGER size{};
    if (error != ERROR_SUCCESS || !GetFileSizeEx(file.get(), &size)) {
        return std::nullopt;
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size.QuadPart));
    std::size_t done = 0;
    while (done < bytes.size()) {
        DWORD read = 0;
        const DWORD part = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - done, 16 << 20));
        if (!ReadFile(file.get(), bytes.data() + done, part, &read, nullptr) || read == 0) {
            return std::nullopt;
        }
        done += read;
    }
    return bytes;
}

DWORD moveFile(const std::wstring& from, const std::wstring& to, DWORD how) {
    return patiently([&]() -> DWORD { return MoveFileExW(from.c_str(), to.c_str(), how) ? ERROR_SUCCESS : GetLastError(); });
}

std::vector<std::wstring> filesIn(const std::wstring& folder, const std::wstring& pattern) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW found{};
    const HANDLE first = FindFirstFileW(pathIn(folder, pattern).c_str(), &found);
    if (first == INVALID_HANDLE_VALUE) {
        return names;
    }
    const Owned<HANDLE, FindClose> search(first);
    do {
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            names.emplace_back(found.cFileName);
        }
    } while (FindNextFileW(search.get(), &found));
    std::ranges::sort(names);
    return names;
}

std::wstring pathIn(const std::wstring& folder, const std::wstring& name) {
    return folder + (folder.ends_with(L'\\') ? L"" : L"\\") + name;
}

Written writeInto(const std::wstring& folder, const std::wstring& stem, const std::wstring& ending,
                  std::span<const std::byte> bytes, std::uint64_t fileTime, const WriteNew& write) {
    // Writing would fail anyway. But some errors then say less about what is wrong.
    const DWORD about = GetFileAttributesW(folder.c_str());
    if (about == INVALID_FILE_ATTRIBUTES) {
        return {.error = GetLastError(), .path = {}};
    }
    if ((about & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return {.error = ERROR_PATH_NOT_FOUND, .path = {}};
    }
    const std::wstring unfinished = unfinishedName(pathIn(folder, stem + ending));
    if (const DWORD error = writeUnfinished(unfinished, bytes, fileTime, write); error != ERROR_SUCCESS) {
        return {.error = error, .path = {}};
    }
    std::wstring name = stem;
    DWORD error = ERROR_ALREADY_EXISTS;
    for (int i = 0; i < MostNames; ++i, name = nextName(name)) {
        const std::wstring path = pathIn(folder, name + ending);
        // Without the wish to replace, this fails if anything has the name.
        error = patiently([&]() -> DWORD {
            if (MoveFileExW(unfinished.c_str(), path.c_str(), 0)) {
                return ERROR_SUCCESS;
            }
            const DWORD why = GetLastError();
            return exists(path) ? ERROR_ALREADY_EXISTS : why;
        });
        if (error == ERROR_SUCCESS) {
            return {.error = ERROR_SUCCESS, .path = path};
        }
        if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS && !exists(path)) {
            break;
        }
    }
    DeleteFileW(unfinished.c_str());
    return {.error = error, .path = {}};
}

Written writeOver(const std::wstring& path, std::span<const std::byte> bytes, std::uint64_t fileTime,
                  const WriteNew& write) {
    const std::wstring unfinished = unfinishedName(path);
    DWORD error = writeUnfinished(unfinished, bytes, fileTime, write);
    if (error == ERROR_SUCCESS) {
        // Down to the disk before it takes the place of something that is whole.
        const Handle file(CreateFileW(unfinished.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        if (file && file.get() != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(file.get());
        }
    }
    if (error == ERROR_SUCCESS) {
        // Keeps what else belongs to the file, such as who may read it.
        error = patiently([&]() -> DWORD {
            const BOOL worked = ReplaceFileW(path.c_str(), unfinished.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr);
            return worked ? ERROR_SUCCESS : GetLastError();
        });
        if (error == ERROR_SUCCESS) {
            setTime(path, fileTime);
            return {.error = ERROR_SUCCESS, .path = path};
        }
        DeleteFileW(unfinished.c_str());
    }
    return {.error = error, .path = {}};
}

void removeUnfinished(const std::wstring& path) {
    const std::size_t end = path.rfind(L'\\');
    const std::wstring folder = path.substr(0, end);
    // Its name has the number of the process that wrote it, which is gone.
    for (const std::wstring& name : filesIn(folder, path.substr(end + 1) + L".*" + UnfinishedEnding)) {
        DeleteFileW(pathIn(folder, name).c_str());
    }
}

std::uint64_t stampOf(const std::wstring& path) noexcept {
    WIN32_FILE_ATTRIBUTE_DATA about{};
    return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &about) ? join(about.ftLastWriteTime) : 0;
}

std::uint64_t sizeOf(const std::wstring& path) noexcept {
    WIN32_FILE_ATTRIBUTE_DATA about{};
    return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &about)
               ? static_cast<std::uint64_t>(about.nFileSizeHigh) << 32 | about.nFileSizeLow
               : 0;
}

SaveFailure reasonFor(DWORD error, const std::wstring& folder) noexcept {
    const bool onNetwork = folder.starts_with(L"\\\\");
    switch (error) {
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
        case ERROR_DISK_QUOTA_EXCEEDED: return SaveFailure::DiskFull;
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
        case ERROR_USER_MAPPED_FILE:
        case ERROR_UNABLE_TO_REMOVE_REPLACED:
        case ERROR_UNABLE_TO_MOVE_REPLACEMENT: return SaveFailure::FileInUse;
        case ERROR_NOT_READY:
        case ERROR_DEV_NOT_EXIST: return onNetwork ? SaveFailure::NetworkGone : SaveFailure::DriveGone;
        case ERROR_BAD_NETPATH:
        case ERROR_BAD_NET_NAME:
        case ERROR_NETNAME_DELETED:
        case ERROR_NETWORK_UNREACHABLE:
        case ERROR_HOST_UNREACHABLE:
        case ERROR_UNEXP_NET_ERR:
        case ERROR_SEM_TIMEOUT: return SaveFailure::NetworkGone;
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_DRIVE:
        case ERROR_DIRECTORY:
        case ERROR_INVALID_NAME: {
            if (onNetwork) {
                return SaveFailure::FolderGone;
            }
            // "D:" with nothing in it: the drive isn't there, which is another matter than a
            // folder that was deleted.
            const std::wstring drive = folder.substr(0, 3);
            return drive.size() == 3 && drive[1] == L':' && !exists(drive) ? SaveFailure::DriveGone
                                                                           : SaveFailure::FolderGone;
        }
        // Whatever else keeps us out, the folder is there and won't take the file.
        default: return SaveFailure::NoPermission;
    }
}

}  // namespace snip::files
