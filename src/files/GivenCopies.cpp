#include "files/GivenCopies.h"

#include "core/FileNames.h"
#include "win/Handle.h"

#include <algorithm>

namespace snip::files {

namespace {

bool isOurs(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0;
}

// Its day begins again.
void setTime(const std::wstring& path, std::uint64_t time) {
    const Handle file(CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    const FILETIME written{static_cast<DWORD>(time), static_cast<DWORD>(time >> 32)};
    if (file && file.get() != INVALID_HANDLE_VALUE) {
        SetFileTime(file.get(), nullptr, nullptr, &written);
    }
}

}  // namespace

Written giveCopy(const std::wstring& ownFolder, const std::wstring& name, std::span<const std::byte> bytes, const WriteNew& write) {
    const std::wstring folder = pathIn(ownFolder, GivenFolder);
    CreateDirectoryW(folder.c_str(), nullptr);
    const std::uint64_t now = Moment::now().fileTime;
    if (const std::wstring before = pathIn(folder, name); isOurs(before) && sizeOf(before) == bytes.size()) {
        if (const auto its = readWhole(before); its && std::ranges::equal(*its, bytes)) {
            setTime(before, now);
            return {.error = ERROR_SUCCESS, .path = before};
        }
    }
    Written file = writeInto(folder, stemOf(name), endingOf(name), bytes, now, write);
    if (file.error == ERROR_SUCCESS) {
        SetFileAttributesW(file.path.c_str(), FILE_ATTRIBUTE_READONLY);
    }
    return file;
}

void cleanGiven(const std::wstring& ownFolder, std::uint64_t age) {
    const std::wstring folder = pathIn(ownFolder, GivenFolder);
    const std::uint64_t now = Moment::now().fileTime;
    for (const std::wstring& name : filesIn(folder)) {
        const std::wstring path = pathIn(folder, name);
        if (stampOf(path) + age > now) {
            continue;
        }
        if (name.ends_with(UnfinishedEnding)) {
            DeleteFileW(path.c_str());  // half a file, from a crash
        } else if (isOurs(path)) {
            // Windows deletes nothing that can't be changed.
            SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
            if (!DeleteFileW(path.c_str())) {
                SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY);  // somebody has it open, so it goes the next time
            }
        }
    }
    RemoveDirectoryW(folder.c_str());  // which Windows does only if it is empty
}

}  // namespace snip::files
