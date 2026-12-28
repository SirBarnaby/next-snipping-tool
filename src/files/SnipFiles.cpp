#include "files/SnipFiles.h"

#include "core/RecordingNumber.h"
#include "core/WaitingNote.h"
#include "files/Png.h"
#include "win/Com.h"
#include "win/Handle.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace snip::files {

namespace {

constexpr wchar_t NoteEnding[] = L".waiting";
constexpr wchar_t RecentList[] = L"recent.list";
constexpr std::uint64_t Minute = Day / 24 / 60;

void makeFolder(const std::wstring& path) {
    if (CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) {
        return;
    }
    const std::size_t end = path.rfind(L'\\');
    if (GetLastError() == ERROR_PATH_NOT_FOUND && end != std::wstring::npos) {
        makeFolder(path.substr(0, end));
        CreateDirectoryW(path.c_str(), nullptr);
    }
}

std::wstring endingOf(const std::wstring& path) {
    const std::size_t dot = path.rfind(L'.');
    return dot == std::wstring::npos ? std::wstring{} : path.substr(dot);
}

std::wstring stemOf(const std::wstring& path) {
    const std::size_t start = path.rfind(L'\\') + 1;  // 0 if there is none
    return path.substr(start, path.rfind(L'.') - start);
}

// USB sticks keep the time of a file in steps of two seconds.
bool isSameTime(std::uint64_t a, std::uint64_t b) {
    constexpr std::uint64_t Step = 2ull * 10'000'000;
    return (a > b ? a - b : b - a) <= Step;
}

void dropNote(const std::wstring& ownFile) {
    DeleteFileW((ownFile + NoteEnding).c_str());
}

// Whether it is still to be saved somewhere.
bool waits(const std::wstring& ownFile) {
    return GetFileAttributesW((ownFile + NoteEnding).c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::span<const std::byte> bytesOf(const std::wstring& words) {
    return std::as_bytes(std::span(words));
}

// Empty if there are none.
std::wstring wordsIn(const std::wstring& path) {
    std::wstring words;
    if (const auto bytes = readWhole(path)) {
        words.resize(bytes->size() / sizeof(wchar_t));
        std::memcpy(words.data(), bytes->data(), words.size() * sizeof(wchar_t));
    }
    return words;
}

}  // namespace

SnipFiles::SnipFiles(std::wstring ownFolder, Events events, WriteNew write, std::wstring usualFolder)
    : ownFolder_(std::move(ownFolder)),
      usualFolder_(std::move(usualFolder)),
      events_(std::move(events)),
      write_(std::move(write)) {
    makeFolder(ownFolder_);
    findLeft();
    findRecent();
    thread_ = std::thread([this] { run(); });
}

SnipFiles::~SnipFiles() {
    (void)finish(std::chrono::milliseconds(500));
    isHurrying_ = true;
    while (WaitForSingleObject(thread_.native_handle(), 50) == WAIT_TIMEOUT) {
        // A network folder that doesn't answer can hold a call for a minute.
        if (isDelivering_) {
            CancelSynchronousIo(thread_.native_handle());
        }
    }
    thread_.join();
}

void SnipFiles::findLeft() {
    for (const std::wstring& name : filesIn(ownFolder_)) {
        const std::wstring path = pathIn(ownFolder_, name);
        if (name.ends_with(UnfinishedEnding)) {
            DeleteFileW(path.c_str());  // half a file, from a crash
            continue;
        }
        if (!name.ends_with(NoteEnding)) {
            continue;
        }
        const std::wstring ownFile = path.substr(0, path.size() - std::size(NoteEnding) + 1);
        const auto note = readNote(wordsIn(path));
        if (!note || stampOf(ownFile) == 0) {
            DeleteFileW(path.c_str());  // it says nothing, or about nothing
            continue;
        }
        const SnipNumber snip = static_cast<SnipNumber>(left_.size()) + 1;
        left_.push_back({.snip = snip,
                         .folder = note->folder,
                         .ownFile = ownFile,
                         .recording = note->recording,
                         .taken = note->fileTime,
                         .stem = note->stem,
                         .versions = {ownFile}});
        items_[snip] = {.picture = {},
                        .stem = note->stem,
                        .ownFile = ownFile,
                        .fileTime = note->fileTime,
                        .recording = note->recording,
                        .saved = {},
                        .isLeft = true};
    }
}

void SnipFiles::findRecent() {
    const std::uint64_t now = Moment::now().fileTime;
    for (RecentSnip& snip : readRecent(wordsIn(pathIn(ownFolder_, RecentList)))) {
        snip.ownFile = snip.ownFile.empty() ? std::wstring{} : pathIn(ownFolder_, snip.ownFile);
        if (stampOf(snip.ownFile) == 0) {
            snip.ownFile.clear();
        }
        for (std::wstring& each : snip.versions) {
            each = pathIn(ownFolder_, each);
        }
        std::erase_if(snip.versions, [](const std::wstring& each) { return stampOf(each) == 0; });
        const auto left = std::ranges::find(left_, snip.ownFile, &Left::ownFile);
        if (!snip.ownFile.empty() && left != left_.end()) {
            left->place = snip.place;
            if (!snip.versions.empty()) {
                left->versions = std::move(snip.versions);
            }
            continue;
        }
        if (snip.taken + Day < now || (snip.ownFile.empty() && snip.saved.place.empty())) {
            continue;
        }
        snip.number = firstFreeNumber();
        items_[snip.number] = {.picture = {},
                               .stem = snip.stem,
                               .ownFile = snip.ownFile,
                               .fileTime = snip.taken,
                               .recording = snip.recording,
                               .saved = snip.saved};
        recent_.push_back(std::move(snip));
    }
}

void SnipFiles::remember(std::vector<RecentSnip> recent) {
    {
        const std::scoped_lock lock(mutex_);
        if (std::exchange(toRemember_, std::move(recent))) {
            return;  // it is written with this one instead
        }
    }
    hand([this] {
        std::vector<RecentSnip> list;
        {
            const std::scoped_lock lock(mutex_);
            list = *std::exchange(toRemember_, std::nullopt);
        }
        // Without it nothing is lost but the way back to some of them.
        (void)writeWords(pathIn(ownFolder_, RecentList), write(list));
    });
}

void SnipFiles::add(SnipNumber snip, std::shared_ptr<const Image> picture, std::wstring stem, Moment taken,
                    std::optional<Folder> folder) {
    hand([this, snip, picture = std::move(picture), stem = std::move(stem), taken, folder = std::move(folder)]() mutable {
        Item& item = items_[snip];
        item = {.picture = std::move(picture), .stem = stem, .ownFile = {}, .fileTime = taken.fileTime, .recording = 0, .saved = {}};
        if (folder) {
            deliver(snip, item, *folder);
        } else {
            (void)keep(snip, item, nullptr);
        }
    });
}

void SnipFiles::addFile(SnipNumber snip, std::uint64_t recording, std::wstring file, std::wstring stem, Moment taken,
                        std::optional<Folder> folder, bool isPart) {
    hand([this, snip, recording, file = std::move(file), stem = std::move(stem), taken, folder = std::move(folder), isPart] {
        Item& item = items_[snip];
        if (folder && !item.saved.place.empty()) {
            // It got its file while this one was on its way, and nobody could know that yet.
            replaceSaved(snip, recording, file, Saved(item.saved), taken, isPart);
            return;
        }
        const bool isNew = item.ownFile.empty() && !item.picture;
        Item next{.picture = {}, .stem = stem, .ownFile = {}, .fileTime = taken.fileTime, .recording = recording, .saved = {}};
        if (!takeIn(snip, next, isNew ? Version::Taken : Version::Changed, file, folder ? &*folder : nullptr)) {
            return;  // the version before is still safe
        }
        takeOver(snip, std::move(next), isPart);
        if (folder) {
            deliver(snip, item, *folder);
        }
    });
}

bool SnipFiles::hasPlace(const Item& item) {
    return !item.saved.place.empty() || item.picture ||
           (!item.ownFile.empty() && waits(item.ownFile));
}

void SnipFiles::addCopy(SnipNumber snip, std::uint64_t recording, std::wstring file, std::wstring stem, Moment taken) {
    hand([this, snip, recording, file = std::move(file), stem = std::move(stem), taken] {
        Item copy{.picture = {}, .stem = stem, .ownFile = {}, .fileTime = taken.fileTime, .recording = recording, .saved = {}};
        if (takeIn(snip, copy, Version::Copied, file, nullptr)) {
            if (Item& item = items_[snip]; !hasPlace(item)) {
                item = std::move(copy);
            }
        }
    });
}

void SnipFiles::save(const SaveJob& job) {
    hand([this, job] {
        const auto found = items_.find(job.snip);
        if (found != items_.end()) {
            deliver(job.snip, found->second, job.folder);
        }
    });
}

void SnipFiles::saveAgain(SnipNumber snip, std::uint64_t recording, std::wstring file, const Saved& before,
                          Moment changed, bool isPart) {
    hand([this, snip, recording, file = std::move(file), before, changed, isPart] {
        replaceSaved(snip, recording, file, before, changed, isPart);
    });
}

void SnipFiles::saveAs(SnipNumber snip, std::uint64_t recording, std::wstring file, std::wstring place, Moment changed) {
    hand([this, snip, recording, file = std::move(file), place = std::move(place), changed] {
        putAt(snip, recording, file, {.place = place, .stamp = stampOf(place)}, changed, false);
    });
}

void SnipFiles::replaceSaved(SnipNumber snip, std::uint64_t recording, const std::wstring& file, const Saved& given,
                             Moment changed, bool isPart) {
    // It may have been saved or moved once more while this one was on its way.
    const Saved known = items_[snip].saved;
    Saved before = known.place.empty() ? given : known;
    if (isPart) {
        before.stamp = 0;  // so it is another file, which is not written over
    }
    putAt(snip, recording, file, before, changed, isPart);
}

void SnipFiles::putAt(SnipNumber snip, std::uint64_t recording, const std::wstring& file, const Saved& before, Moment changed,
                      bool isPart) {
    Item next{.picture = {},
              .stem = stemOf(before.place),
              .ownFile = {},
              .fileTime = changed.fileTime,
              .recording = recording,
              .saved = before};
    const Folder folder = folderAt(folderOf(before.place));
    if (!takeIn(snip, next, Version::Changed, file, &folder)) {
        return;  // the version before is still safe
    }
    takeOver(snip, std::move(next), isPart);
    deliverAgain(snip, items_[snip]);
}

// A new version goes on in the place of the one before, also of one that was still waiting for the folder.
void SnipFiles::takeOver(SnipNumber snip, Item next, bool isPart) {
    Item& item = items_[snip];
    next.whole = std::move(item.whole);
    if (isPart && !next.whole && item.saved.place.empty() && !item.ownFile.empty() && waits(item.ownFile)) {
        // After the next start it is a GIF of its own. With the same number a later version of this one would
        // take its place.
        if (auto itsNote = readNote(wordsIn(item.ownFile + NoteEnding))) {
            itsNote->recording = newRecordingNumber();
            (void)writeWords(item.ownFile + NoteEnding, write(*itsNote));
        }
        next.whole = {.ownFile = item.ownFile, .stem = item.stem, .fileTime = item.fileTime};
    } else if (!item.ownFile.empty()) {
        dropNote(item.ownFile);
    }
    item = std::move(next);
    dropWaiting(snip, item.recording);
}

// If the app ends before this has worked, its note takes care of it at the next start.
DWORD SnipFiles::deliverWhole(Item& item, const std::wstring& folder) {
    const auto bytes = item.whole ? readWhole(item.whole->ownFile) : std::nullopt;
    if (bytes) {
        const std::wstring& ownFile = item.whole->ownFile;
        const Written file = writeInto(folder, item.whole->stem, endingOf(ownFile), *bytes, item.whole->fileTime, write_);
        if (file.error != ERROR_SUCCESS) {
            return file.error;
        }
        dropNote(ownFile);
    }
    item.whole.reset();
    return ERROR_SUCCESS;
}

// A place in our own folder that nothing has. Only this thread puts anything there.
std::wstring SnipFiles::freePlace(const std::wstring& stem, const std::wstring& ending) const {
    std::wstring name = stem;
    for (;; name = nextName(name)) {
        std::wstring path = pathIn(ownFolder_, name + ending);
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
            return path;
        }
    }
}

// Brings a file into our own folder. The note comes first. If everything stops between the two,
// the note says something about nothing, which is harmless. The other way round the snip would lie
// here and never get to its folder.
DWORD SnipFiles::putOwn(SnipNumber snip, Item& item, Version version, const std::wstring& ending, const Folder* folder,
                        const std::function<DWORD(const std::wstring& place)>& put) {
    const std::wstring place = freePlace(item.stem, ending);
    DWORD error = folder ? note(place, item, *folder) : ERROR_SUCCESS;
    if (error == ERROR_SUCCESS) {
        error = put(place);
    }
    if (error != ERROR_SUCCESS) {
        dropNote(place);
        return error;
    }
    item.ownFile = place;
    events_.kept(snip, place, version);
    return ERROR_SUCCESS;
}

// Writes our own copy if there is none yet. `packed` gets the file's bytes if they were made here.
bool SnipFiles::keep(SnipNumber snip, Item& item, const Folder* folder, std::vector<std::byte>* packed) {
    if (!item.ownFile.empty()) {
        return !folder || note(item.ownFile, item, *folder) == ERROR_SUCCESS;
    }
    if (!item.picture) {
        return false;  // our copy is gone, and what was saved is still there
    }
    const DWORD error = putOwn(snip, item, Version::Taken, L".png", folder, [&](const std::wstring& place) -> DWORD {
        try {
            std::vector<std::byte> bytes = toPng(*item.picture);
            const DWORD result = writeInto(ownFolder_, stemOf(place), L".png", bytes, item.fileTime, write_).error;
            if (packed) {
                *packed = std::move(bytes);
            }
            return result;
        } catch (const std::exception&) {
            return ERROR_DISK_FULL;  // too little memory to pack it, which is told in the same way
        }
    });
    if (error != ERROR_SUCCESS) {
        events_.notKept(snip, reasonFor(error, ownFolder_));
        return false;
    }
    item.picture.reset();  // from here on there is the file
    return true;
}

// Moves a finished file into our own folder.
bool SnipFiles::takeIn(SnipNumber snip, Item& item, Version version, const std::wstring& file, const Folder* folder) {
    const DWORD error = putOwn(snip, item, version, endingOf(file), folder, [&](const std::wstring& place) -> DWORD {
        return moveFile(file, place);
    });
    if (error != ERROR_SUCCESS) {
        events_.refused(snip, reasonFor(error, ownFolder_), version);
    }
    return error == ERROR_SUCCESS;
}

// The same GIF was handed over twice, so only the newer one goes on.
void SnipFiles::dropWaiting(SnipNumber newOne, std::uint64_t recording) {
    if (recording == 0) {
        return;
    }
    for (auto& [snip, item] : items_) {
        if (snip != newOne && item.recording == recording && !item.ownFile.empty()) {
            dropNote(item.ownFile);
            DeleteFileW(item.ownFile.c_str());
            item = {};
        }
    }
}

DWORD SnipFiles::note(const std::wstring& ownFile, const Item& item, const Folder& folder) {
    const std::wstring words =
        write({.folder = folder, .stem = item.stem, .fileTime = item.fileTime, .recording = item.recording});
    return writeWords(ownFile + NoteEnding, words);
}

DWORD SnipFiles::writeWords(const std::wstring& path, const std::wstring& words) {
    const std::wstring unfinished = path + UnfinishedEnding;
    const DWORD error = write_(unfinished, bytesOf(words));
    if (error != ERROR_SUCCESS) {
        DeleteFileW(unfinished.c_str());
        return error;
    }
    return moveFile(unfinished, path, MOVEFILE_REPLACE_EXISTING);
}

void SnipFiles::deliver(SnipNumber snip, Item& item, const Folder& folder) {
    std::vector<std::byte> bytes;  // of the file, if they are at hand
    const bool kept = keep(snip, item, &folder, &bytes);
    if (!kept && !item.picture) {
        if (!item.ownFile.empty()) {
            events_.failed(snip, SaveFailure::DiskFull);  // not even room for the note
        }
        return;
    }
    // Without room for our own copy the chosen folder may still have some, so it is tried.
    if (kept && isHurrying_) {
        return;  // its note takes care of the rest at the next start
    }
    if (kept && bytes.empty()) {
        auto own = readWhole(item.ownFile);
        if (!own) {
            events_.failed(snip, reasonFor(GetLastError(), ownFolder_));
            return;
        }
        bytes = std::move(*own);
    } else if (bytes.empty()) {
        bytes = toPng(*item.picture);
    }
    const std::wstring ending = kept ? endingOf(item.ownFile) : L".png";

    const std::wstring wanted = pathIn(folder.path, item.stem + ending);
    isDelivering_ = true;
    if (folder.path == usualFolder_) {
        // Windows makes this one with its first screenshot, so it may not be there yet. Any other
        // folder that is missing was moved or deleted by someone.
        CreateDirectoryW(folder.path.c_str(), nullptr);
    }
    bool isThere = false;
    if (std::exchange(item.isLeft, false)) {
        removeUnfinished(wanted);  // nobody else would ever tidy up in that folder
        // It may have got there right before the crash, so that only its note is left.
        isThere = isSameTime(stampOf(wanted), item.fileTime) && sizeOf(wanted) == bytes.size() && readWhole(wanted) == bytes;
    }
    Written file{.error = deliverWhole(item, folder.path), .path = wanted};
    if (file.error == ERROR_SUCCESS && !isThere) {
        file = writeInto(folder.path, item.stem, ending, bytes, item.fileTime, write_);
    }
    isDelivering_ = false;
    tell(snip, item, file, folder.path);
}

void SnipFiles::tell(SnipNumber snip, Item& item, const Written& file, const std::wstring& folder) {
    if (file.error != ERROR_SUCCESS) {
        events_.failed(snip, reasonFor(file.error, folder));
        return;
    }
    if (!item.ownFile.empty()) {
        dropNote(item.ownFile);
    }
    item.saved = {.place = file.path, .stamp = stampOf(file.path)};
    events_.saved(snip, item.saved, item.ownFile);
}

void SnipFiles::deliverAgain(SnipNumber snip, Item& item) {
    const std::wstring folder = folderOf(item.saved.place);
    const auto bytes = readWhole(item.ownFile);
    if (!bytes) {
        events_.failed(snip, reasonFor(GetLastError(), ownFolder_));
        return;
    }
    isDelivering_ = true;
    const std::uint64_t there = stampOf(item.saved.place);
    Written file{.error = deliverWhole(item, folder), .path = {}};
    if (file.error != ERROR_SUCCESS) {
        // Both wait for the folder now.
    } else if (there == item.saved.stamp && there != 0) {
        file = writeOver(item.saved.place, *bytes, item.fileTime, write_);
    } else {
        // Someone has changed it, put another one there or taken it away.
        file = writeInto(folder, there == 0 ? item.stem : nextName(item.stem), endingOf(item.ownFile), *bytes,
                         item.fileTime, write_);
    }
    isDelivering_ = false;
    // If it failed, it waits for that folder like any other. A file that is in use there keeps its
    // name, and this one gets its own beside it.
    tell(snip, item, file, folder);
}

void SnipFiles::move(SnipNumber snip, Folder folder) {
    hand([this, snip, folder = std::move(folder)] {
        const auto found = items_.find(snip);
        if (found == items_.end()) {
            return;
        }
        Item& item = found->second;
        const Saved before = item.saved;
        item.saved = {};
        deliver(snip, item, folder);
        if (item.saved.place.empty()) {
            item.saved = before;  // it stays where it was, and waits for the new folder
        } else if (!before.place.empty() && stampOf(before.place) == before.stamp && before.place != item.saved.place) {
            DeleteFileW(before.place.c_str());
        }
    });
}

std::optional<std::vector<std::byte>> SnipFiles::readSaved(const Saved& saved) {
    if (saved.place.empty()) {
        return std::nullopt;
    }
    isDelivering_ = true;  // so that the end of the program doesn't wait for it
    auto bytes = stampOf(saved.place) == saved.stamp ? readWhole(saved.place) : std::nullopt;
    isDelivering_ = false;
    return bytes;
}

void SnipFiles::keepCopy(SnipNumber snip, std::uint64_t recording, const Saved& saved) {
    hand([this, snip, recording, saved] {
        const auto bytes = readSaved(saved);
        if (!bytes) {
            events_.refused(snip, SaveFailure::FolderGone, Version::Copied);
            return;
        }
        const std::wstring place = freePlace(stemOf(saved.place), endingOf(saved.place));
        const Written own = writeInto(ownFolder_, stemOf(place), endingOf(place), *bytes, saved.stamp, write_);
        if (own.error != ERROR_SUCCESS) {
            events_.refused(snip, reasonFor(own.error, ownFolder_), Version::Copied);
            return;
        }
        if (Item& item = items_[snip]; !hasPlace(item)) {
            item = {.picture = {},
                    .stem = stemOf(saved.place),
                    .ownFile = own.path,
                    .fileTime = saved.stamp,
                    .recording = recording,
                    .saved = saved};
        } else if (item.ownFile.empty() && !item.picture) {
            item.ownFile = own.path;  // ours was dropped, since it is saved
        }
        events_.kept(snip, own.path, Version::Copied);
    });
}

void SnipFiles::dropOwn(SnipNumber snip, std::vector<std::wstring> versions) {
    hand([this, snip, versions = std::move(versions)]() mutable {
        const auto found = items_.find(snip);
        if (found != items_.end() && !found->second.ownFile.empty()) {
            versions.push_back(found->second.ownFile);
        }
        for (const std::wstring& each : versions) {
            if (waits(each)) {
                continue;
            }
            DeleteFileW(each.c_str());
            if (found != items_.end() && found->second.ownFile == each) {
                found->second.ownFile.clear();
            }
        }
        if (found != items_.end() && found->second.ownFile.empty() && found->second.saved.place.empty() && !found->second.picture) {
            items_.erase(found);
        }
    });
}

void SnipFiles::dropVersions(std::vector<std::wstring> versions) {
    hand([versions = std::move(versions)] {
        for (const std::wstring& each : versions) {
            if (!waits(each)) {
                DeleteFileW(each.c_str());
            }
        }
    });
}

void SnipFiles::forgetSaved(SnipNumber snip) {
    hand([this, snip] {
        if (const auto found = items_.find(snip); found != items_.end()) {
            found->second.saved = {};
        }
    });
}

void SnipFiles::cleanUp(bool all, std::vector<std::wstring> needed) {
    hand([this, all, needed = std::move(needed)] {
        const std::uint64_t now = Moment::now().fileTime;
        const std::vector<std::wstring> names = filesIn(ownFolder_);
        for (const std::wstring& name : names) {
            const std::wstring path = pathIn(ownFolder_, name);
            const bool isOurs = name.ends_with(L".png") || name.ends_with(L".gif");
            // What came just now may be on its way to us, as from a window for drawing.
            const bool isOld = stampOf(path) + (all ? Minute : Day) < now;
            const bool isToBeSaved = std::ranges::binary_search(names, name + NoteEnding);
            if (isOurs && isOld && !isToBeSaved && std::ranges::find(needed, path) == needed.end()) {
                DeleteFileW(path.c_str());
                std::erase_if(items_, [&](auto& item) {
                    const bool isIt = item.second.ownFile == path;
                    if (isIt) {
                        item.second.ownFile.clear();
                    }
                    return isIt && item.second.saved.place.empty();
                });
            }
        }
    });
}

void SnipFiles::hand(std::function<void()> work) {
    const std::scoped_lock lock(mutex_);
    if (!isEnding_) {
        work_.push_back(std::move(work));
        changed_.notify_all();
    }
}

void SnipFiles::settle(std::chrono::milliseconds longest) {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, longest, [this] { return work_.empty() && !isBusy_; });
}

bool SnipFiles::finish(std::chrono::milliseconds longest) {
    std::unique_lock lock(mutex_);
    isEnding_ = true;
    changed_.notify_all();
    return changed_.wait_for(lock, longest, [this] { return work_.empty() && !isBusy_; });
}

void SnipFiles::run() noexcept {
    const ComHere com;
    for (;;) {
        std::function<void()> work;
        {
            std::unique_lock lock(mutex_);
            isBusy_ = false;
            changed_.notify_all();
            changed_.wait(lock, [this] { return !work_.empty() || isEnding_; });
            if (work_.empty()) {
                break;
            }
            work = std::move(work_.front());
            work_.pop_front();
            isBusy_ = true;
        }
        try {
            work();
        } catch (...) {
            // Out of memory, or a picture that Windows can't pack. The next one may still work.
        }
    }
}

}  // namespace snip::files
