#include "files/GivenCopies.h"

#include "core/FileNames.h"
#include "core/Number.h"
#include "core/Split.h"
#include "win/Handle.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

namespace snip::files {

namespace {

constexpr wchar_t FirstLine[] = L"given, 1";

// How a copy was written. Whoever changes it or puts another file there makes it theirs.
struct Note {
    std::uint64_t given = 0;
    std::uint64_t until = 0;
    std::uint64_t stamp = 0;
    std::uint64_t size = 0;
};

std::wstring wordsOf(const Note& note) {
    std::wstring words = FirstLine;
    for (const std::uint64_t each : {note.given, note.until, note.stamp, note.size}) {
        words += L'\n' + std::to_wstring(each);
    }
    return words;
}

std::optional<Note> readNote(const std::wstring& path) {
    const auto bytes = readWhole(path);
    std::wstring words(bytes ? bytes->size() / sizeof(wchar_t) : 0, L'\0');
    if (!words.empty()) {
        std::memcpy(words.data(), bytes->data(), words.size() * sizeof(wchar_t));
    }
    const auto lines = split(words, L'\n');
    if (lines.size() != 5 || lines[0] != FirstLine) {
        return std::nullopt;
    }
    std::uint64_t numbers[4]{};
    for (std::size_t i = 0; i < std::size(numbers); ++i) {
        const auto number = readNumber(lines[i + 1]);
        if (!number) {
            return std::nullopt;
        }
        numbers[i] = *number;
    }
    return Note{.given = numbers[0], .until = numbers[1], .stamp = numbers[2], .size = numbers[3]};
}

// One process at a time, or one could give a copy that another is just removing. Nobody waits long for it.
class Turn {
public:
    explicit Turn(const std::wstring& ownFolder)
        : mutex_(CreateMutexW(nullptr, FALSE, (L"Local\\SnippingGiven" + std::to_wstring(std::hash<std::wstring>()(ownFolder))).c_str())) {
        constexpr DWORD LongestMs = 5000;
        const DWORD result = mutex_ ? WaitForSingleObject(mutex_.get(), LongestMs) : WAIT_FAILED;
        has_ = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
    }
    ~Turn() {
        if (has_) {
            ReleaseMutex(mutex_.get());
        }
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

private:
    Handle mutex_;
    bool has_ = false;
};

struct Copy {
    std::wstring file;
    std::wstring note;
};

class Given {
public:
    explicit Given(const std::wstring& ownFolder) : own_(ownFolder), folder_(pathIn(ownFolder, GivenFolder)), turn_(ownFolder) {}

    [[nodiscard]] const std::wstring& folder() const noexcept { return folder_; }
    // A link to another folder is none of ours, and nothing in there is touched.
    [[nodiscard]] bool isLink() const noexcept {
        const DWORD attributes = GetFileAttributesW(folder_.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    }
    [[nodiscard]] Copy copyOf(const std::wstring& name) const { return {.file = pathIn(folder_, name), .note = pathIn(own_, name + GivenNote)}; }
    [[nodiscard]] std::vector<std::wstring> names() const {
        std::vector<std::wstring> names = filesIn(own_, std::wstring(L"*") + GivenNote);
        for (std::wstring& name : names) {
            name.resize(name.size() - std::size(GivenNote) + 1);
        }
        return names;
    }
    // What it says if the copy is still as it was written.
    [[nodiscard]] std::optional<Note> fitting(const Copy& copy) const {
        const auto note = readNote(copy.note);
        return note && !isLink() && stampOf(copy.file) == note->stamp && sizeOf(copy.file) == note->size ? note : std::nullopt;
    }
    // False if somebody has it open. Then its note stays, and it goes the next time.
    [[nodiscard]] bool remove(const Copy& copy) const {
        if (fitting(copy)) {
            // Windows deletes nothing that can't be changed.
            SetFileAttributesW(copy.file.c_str(), FILE_ATTRIBUTE_NORMAL);
            if (!DeleteFileW(copy.file.c_str())) {
                SetFileAttributesW(copy.file.c_str(), FILE_ATTRIBUTE_READONLY);
                return false;
            }
        } else if (!isLink()) {
            removeUnfinished(copy.file);  // from a crash, if there is no copy yet
        }
        DeleteFileW(copy.note.c_str());
        return true;
    }

private:
    std::wstring own_;
    std::wstring folder_;
    Turn turn_;
};

DWORD writeNote(const Copy& copy, const Note& note, const WriteNew& write) {
    const std::wstring words = wordsOf(note);
    const std::wstring unfinished = copy.note + UnfinishedEnding;
    if (const DWORD error = write(unfinished, std::as_bytes(std::span(words))); error != ERROR_SUCCESS) {
        DeleteFileW(unfinished.c_str());
        return error;
    }
    return moveFile(unfinished, copy.note, MOVEFILE_REPLACE_EXISTING);
}

// Windows takes no longer paths from us, and a file has another ending while it is written.
std::wstring cutToFit(const std::wstring& folder, std::wstring stem, const std::wstring& ending) {
    constexpr std::size_t ForTheRest = 24;  // a number, "." with that of the process, ".tmp", and a backslash
    const std::size_t taken = folder.size() + ending.size() + ForTheRest;
    const std::size_t most = taken + 1 < MAX_PATH ? MAX_PATH - 1 - taken : 1;
    if (stem.size() > most) {
        stem.resize(most);
        if (IS_HIGH_SURROGATE(stem.back())) {
            stem.pop_back();
        }
        while (stem.size() > 1 && (stem.back() == L' ' || stem.back() == L'.')) {
            stem.pop_back();
        }
    }
    return stem;
}

bool isNameOf(const std::wstring& stem, const std::wstring& name) {
    if (!name.starts_with(stem)) {
        return false;
    }
    const std::wstring more = name.substr(stem.size());
    return more.empty() || (more.size() > 1 && more[0] == L'_' && std::ranges::all_of(more.substr(1), [](wchar_t each) { return each >= L'0' && each <= L'9'; }));
}

}  // namespace

Written giveCopy(const std::wstring& ownFolder, const std::wstring& name, std::span<const std::byte> bytes, std::uint64_t lasts, const WriteNew& write) {
    const Given given(ownFolder);
    if (given.isLink()) {
        return {.error = ERROR_PATH_NOT_FOUND, .path = {}};
    }
    const std::uint64_t now = Moment::now().fileTime;
    const std::wstring ending = endingOf(name);
    std::wstring stem = cutToFit(given.folder(), stemOf(name), ending);
    Note note{.given = now, .until = now + std::max(lasts, ShortestGiven), .stamp = now, .size = bytes.size()};
    for (Copy copy = given.copyOf(stem + ending);; copy = given.copyOf((stem = nextName(stem)) + ending)) {
        if (stampOf(copy.file) == 0) {
            break;
        }
        if (const auto before = given.fitting(copy); before && before->size == bytes.size()) {
            if (const auto its = readWhole(copy.file); its && std::ranges::equal(*its, bytes)) {
                note.stamp = before->stamp;
                return {.error = writeNote(copy, note, write), .path = copy.file};
            }
        }
    }
    CreateDirectoryW(given.folder().c_str(), nullptr);
    // The note comes first. If everything stops between the two, it says something about nothing, which is harmless.
    const Copy copy = given.copyOf(stem + ending);
    if (const DWORD error = writeNote(copy, note, write); error != ERROR_SUCCESS) {
        return {.error = error, .path = {}};
    }
    Written file = writeInto(given.folder(), stem, ending, bytes, now, write);
    if (file.error != ERROR_SUCCESS) {
        DeleteFileW(copy.note.c_str());
        return file;
    }
    if (file.path != copy.file) {
        // Somebody has saved a file under that name in this very moment.
        DeleteFileW(copy.note.c_str());
        (void)writeNote(given.copyOf(std::filesystem::path(file.path).filename().wstring()), note, write);
    }
    SetFileAttributesW(file.path.c_str(), FILE_ATTRIBUTE_READONLY);
    return file;
}

void cleanGiven(const std::wstring& ownFolder) {
    const Given given(ownFolder);
    const std::uint64_t now = Moment::now().fileTime;
    for (const std::wstring& name : given.names()) {
        const Copy copy = given.copyOf(name);
        const auto note = given.fitting(copy);
        // One from the future is there since the clock was put right.
        if (!note || note->until <= now || note->given > now) {
            (void)given.remove(copy);
        }
    }
    if (!given.isLink()) {
        RemoveDirectoryW(given.folder().c_str());  // which Windows does only if it is empty
    }
}

void dropGiven(const std::wstring& ownFolder, const std::wstring& stem) {
    const Given given(ownFolder);
    const std::uint64_t now = Moment::now().fileTime;
    for (const std::wstring& name : given.names()) {
        const Copy copy = given.copyOf(name);
        auto note = isNameOf(cutToFit(given.folder(), stem, endingOf(name)), stemOf(name)) ? given.fitting(copy) : std::nullopt;
        if (note && note->given + ShortestGiven <= now) {
            (void)given.remove(copy);
        } else if (note) {
            note->until = note->given + ShortestGiven;
            (void)writeNote(copy, *note, writeNew);
        }
    }
}

bool removeGiven(const std::wstring& ownFolder) {
    const Given given(ownFolder);
    constexpr int MostTries = 20;
    for (int i = 0; i < MostTries; ++i) {
        bool isAnyLeft = false;
        for (const std::wstring& name : given.names()) {
            isAnyLeft = !given.remove(given.copyOf(name)) || isAnyLeft;
        }
        if (!isAnyLeft) {
            break;
        }
        Sleep(100);
    }
    if (given.isLink()) {
        return false;  // only the link goes with our folder
    }
    std::error_code none;
    for (std::filesystem::directory_iterator each(given.folder(), none), end; !none && each != end; each.increment(none)) {
        if (!given.fitting(given.copyOf(each->path().filename().wstring()))) {
            return true;
        }
    }
    return false;
}

}  // namespace snip::files
