#include "app/Removal.h"

#include "app/Shell.h"
#include "files/SnipFiles.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <map>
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

bool isApp(const std::vector<HWND>& windows) {
    return std::ranges::any_of(windows, [](HWND window) { return classOf(window).starts_with(L"SnippingSession"); });
}

void askToEnd(const std::vector<HWND>& windows) {
    for (HWND const window : windows) {
        const std::wstring kind = classOf(window);
        const bool ends = kind.starts_with(L"SnippingSession") || kind.starts_with(L"SnippingControls");
        if (!ends) {
            continue;
        }
        DWORD_PTR agrees = TRUE;
        constexpr UINT LongestMs = 5000;
        SendMessageTimeoutW(window, WM_QUERYENDSESSION, 0, Closing, SMTO_ABORTIFHUNG, LongestMs, &agrees);
        if (agrees) {
            PostMessageW(window, WM_CLOSE, 0, 0);
        } else {
            SetForegroundWindow(window);  // it asks what is to become of its drawing
        }
    }
}

}  // namespace

bool endRunning(const std::function<bool(DWORD process)>& isOurs, std::chrono::milliseconds longest) {
    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(longest.count());
    for (const bool isAppsTurn : {false, true}) {
        std::map<DWORD, Handle> asked;
        for (;; Sleep(20)) {
            auto running = windowsOf(isOurs);
            std::erase_if(running, [&](const auto& each) { return isApp(each.second) != isAppsTurn; });
            std::erase_if(asked, [](const auto& each) { return WaitForSingleObject(each.second.get(), 0) == WAIT_OBJECT_0; });
            if (running.empty() && asked.empty()) {
                break;
            }
            for (const auto& [process, windows] : running) {
                if (!asked.contains(process)) {
                    if (Handle its{OpenProcess(SYNCHRONIZE, FALSE, process)}) {
                        askToEnd(windows);
                        asked.emplace(process, std::move(its));
                    }
                }
            }
            if (GetTickCount64() >= end) {
                return false;
            }
        }
    }
    return true;
}

namespace {

using Left = files::SnipFiles::Left;

// Whether nothing waits any more.
bool saveWhatWaits(const Setup& setup, const std::function<Folder(const Left& left)>& folderFor) {
    std::atomic<bool> isAllSaved = true;
    files::SnipFiles files(setup.places.ownFolder,
                           {.kept = [](auto&&...) {},
                            .notKept = [](auto&&...) {},
                            .saved = [](auto&&...) {},
                            .failed = [&](auto&&...) { isAllSaved = false; },
                            .refused = [](auto&&...) {}},
                           files::writeNew, setup.places.usualFolder.path);
    for (const Left& left : files.leftFromBefore()) {
        files.save({.snip = left.snip, .folder = folderFor(left)});
    }
    constexpr std::chrono::seconds Longest{20};
    return files.finish(Longest) && isAllSaved;
}

}  // namespace

void leaveNothingBehind(const Setup& setup) {
    SignIn(setup.signIn).forget();
    ExplorerMenu(setup.classes).show(false);
    RegDeleteTreeW(HKEY_CURRENT_USER, setup.places.registry.c_str());
    // On a full disk, for one, a snip can't be saved anywhere. It is worth more than a tidy folder.
    if (saveWhatWaits(setup, [](const Left& left) { return left.folder; }) ||
        saveWhatWaits(setup, [&](const Left&) { return setup.places.usualFolder; })) {
        std::error_code ignored;
        std::filesystem::remove_all(setup.places.ownFolder, ignored);
    }
}

}  // namespace snip::app
