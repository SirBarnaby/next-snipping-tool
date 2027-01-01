#include "app/Removal.h"

#include "app/Giving.h"
#include "app/PictureFormats.h"
#include "app/Shell.h"
#include "controls/WindowClass.h"
#include "core/FileNames.h"
#include "files/GivenCopies.h"
#include "files/SnipFiles.h"
#include "recorder/RecordingFiles.h"
#include "recorder/gif/GifRepair.h"
#include "settings/SettingsStore.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace snip::app {

namespace {

constexpr UINT Closing = ENDSESSION_CLOSEAPP;

std::wstring classOf(HWND window) {
    wchar_t name[64]{};
    GetClassNameW(window, name, 64);
    return name;
}

// All top-level windows of ours, by process.
std::map<DWORD, std::vector<HWND>> windowsOf(const std::function<bool(DWORD)>& isOurs) {
    struct Search {
        const std::function<bool(DWORD)>& isOurs;
        std::map<DWORD, std::vector<HWND>> found;
    } search{isOurs, {}};
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto& search = *reinterpret_cast<Search*>(data);
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            if (process != GetCurrentProcessId() && classOf(window).starts_with(L"Snipping") && search.isOurs(process)) {
                search.found[process].push_back(window);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return std::move(search.found);
}

std::vector<HWND> ofKind(const std::vector<HWND>& windows, const wchar_t* kind) {
    std::vector<HWND> found;
    std::ranges::copy_if(windows, std::back_inserter(found), [&](HWND window) { return classOf(window).starts_with(kind); });
    return found;
}

// Those in which somebody can have something unsaved: a drawing, a GIF, and the settings too.
std::vector<HWND> workIn(const std::vector<HWND>& windows) { return ofKind(windows, controls::WindowClass); }

// False if there is nobody to ask yet, as in a program that is only just starting. The GIF editor has
// a session as well, which would end it without a question.
bool askToEnd(const std::vector<HWND>& windows) {
    auto toAsk = workIn(windows);
    for (const wchar_t* const kind : {L"SnippingSession", GivingClass}) {
        toAsk = toAsk.empty() ? ofKind(windows, kind) : std::move(toAsk);
    }
    for (HWND const window : toAsk) {
        DWORD_PTR agrees = TRUE;
        constexpr UINT LongestMs = 5000;
        SendMessageTimeoutW(window, WM_QUERYENDSESSION, 0, Closing, SMTO_ABORTIFHUNG, LongestMs, &agrees);
        if (agrees) {
            PostMessageW(window, WM_CLOSE, 0, 0);
        } else {
            SetForegroundWindow(window);  // it asks what is to become of its drawing
        }
    }
    return !toAsk.empty();
}

}  // namespace

bool endRunning(const std::function<bool(DWORD process)>& isOurs, std::chrono::milliseconds longest) {
    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(longest.count());
    std::map<DWORD, Handle> asked;
    for (;; Sleep(20)) {
        const auto running = windowsOf(isOurs);
        std::erase_if(asked, [](const auto& each) { return WaitForSingleObject(each.second.get(), 0) == WAIT_OBJECT_0; });
        if (running.empty() && asked.empty()) {
            return true;
        }
        const bool isWorkLeft = !asked.empty() || std::ranges::any_of(running, [](const auto& each) { return !workIn(each.second).empty(); });
        for (const auto& [process, windows] : running) {
            const bool isItsTurn = !isWorkLeft || !workIn(windows).empty();
            if (Handle its{isItsTurn && !asked.contains(process) ? OpenProcess(SYNCHRONIZE, FALSE, process) : nullptr};
                its && askToEnd(windows)) {
                asked.emplace(process, std::move(its));
            }
        }
        if (GetTickCount64() >= end) {
            return false;
        }
    }
}

namespace {

using Left = files::SnipFiles::Left;

std::wstring recordingsIn(const Setup& setup) { return files::pathIn(setup.places.ownFolder, L"Recordings"); }

// Whether nothing waits any more. `folder` is for all, or each goes where it was meant to go.
bool saveWhatWaits(const Setup& setup, const std::optional<Folder>& folder) {
    std::atomic<bool> isAllSaved = true;
    files::SnipFiles files(setup.places.ownFolder,
                           {.kept = [](auto&&...) {},
                            .notKept = [&](auto&&...) { isAllSaved = false; },
                            .saved = [](auto&&...) {},
                            .failed = [&](auto&&...) { isAllSaved = false; },
                            .refused = [&](auto&&...) { isAllSaved = false; }},
                           files::writeNew, setup.places.usualFolder.path, packAs);
    for (const Left& left : files.leftFromBefore()) {
        files.save({.snip = left.snip, .folder = folder.value_or(left.folder)});
    }
    // What the next start would have found. Nobody can be asked any more where it is to go.
    const std::wstring chosen = SettingsStore(setup.places.registry).loadFolders().chosen;
    SnipNumber next = files.firstFreeNumber();
    FileNames names;
    for (const auto& gif : recorder::leftBehindIn(recordingsIn(setup))) {
        try {
            if (recorder::gif::finishGif(gif)) {
                const auto now = files::Moment::now();
                files.addFile(next, next, gif.wstring(), names.next(FileKind::Gif, now.wall), now,
                              folder ? *folder : chosen.empty() ? setup.places.usualFolder : folderAt(chosen));
                ++next;
            }
        } catch (const std::exception&) {
            isAllSaved = false;  // it can't be read right now
        }
    }
    constexpr std::chrono::seconds Longest{20};
    return files.finish(Longest) && isAllSaved;
}

}  // namespace

void saveTheRest(const Setup& setup) {
    (void)(saveWhatWaits(setup, std::nullopt) || saveWhatWaits(setup, setup.places.usualFolder));
}

LeftBehind leaveNothingBehind(const Setup& setup, const std::function<bool(DWORD process)>& isOurs) {
    if (!windowsOf(isOurs).empty()) {
        return {};
    }
    SignIn(setup.signIn).forget();
    ExplorerMenu(setup.classes).show(false);
    RegDeleteTreeW(HKEY_CURRENT_USER, setup.places.registry.c_str());
    // On a full disk, for one, a snip can't be saved anywhere. It is worth more than a tidy folder. So
    // is every GIF that is still there, whatever the reason. leftBehindIn() leaves out some of them.
    const std::wstring& own = setup.places.ownFolder;
    if (!files::filesIn(own, L"*.waiting").empty() || !files::filesIn(recordingsIn(setup), L"*.gif").empty()) {
        return {.folder = own, .isUnsaved = true};
    }
    // Another program that had opened a copy of ours may have saved something beside it. That is the person's own, and so
    // is a JPG, which we never make there.
    const bool isAnyBesideGiven = files::removeGiven(own);
    const auto isTheirs = [&](const std::filesystem::path& file) {
        return file.filename() == files::GivenFolder ? isAnyBesideGiven : formatOf(file.wstring()) == PictureFormat::Jpg;
    };
    bool isAnyTheirs = false;
    std::error_code ignored;
    for (std::filesystem::directory_iterator each(own, ignored), end; each != end; each.increment(ignored)) {
        if (isTheirs(each->path())) {
            isAnyTheirs = true;
        } else {
            std::filesystem::remove_all(each->path(), ignored);  // goes on after one that somebody has open
        }
    }
    RemoveDirectoryW(own.c_str());
    return isAnyTheirs ? LeftBehind{.folder = isAnyBesideGiven ? files::pathIn(own, files::GivenFolder) : own} : LeftBehind{};
}

}  // namespace snip::app
