// What setup does while the app has a window of Windows' own open, and what is in a snip when Windows
// draws the pointer into the picture itself.
#include "Journey.h"

#include "win/Handle.h"

#include <cstdlib>

using namespace probe;

namespace {

std::wstring longWord(const wchar_t* name) {
    wchar_t value[1000]{};
    GetEnvironmentVariableW(name, value, 1000);
    return value;
}
void keepPicture(const Journey& journey, const std::wstring& name) {
    (void)snip::files::writeNew((journey.results / (name + L".png")).wstring(), snip::files::toPng(pictureOfTheScreen()));
}
void tellWindows() {
    EnumWindows([](HWND window, LPARAM) -> BOOL {
        if (IsWindowVisible(window)) {
            wchar_t kind[80]{};
            wchar_t title[120]{};
            GetClassNameW(window, kind, 80);
            GetWindowTextW(window, title, 120);
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            if (title[0] != 0) {
                const Rect at = placeOf(window);
                say("          %ls \"%ls\" of %lu at %d, %d, %d x %d\n", kind, title, process, at.left, at.top, at.width(), at.height());
            }
        }
        return TRUE;
    }, 0);
}
HWND folderWindowOf(DWORD ours) {
    for (HWND next = nullptr; (next = FindWindowExW(nullptr, next, L"#32770", nullptr)) != nullptr;) {
        DWORD process = 0;
        GetWindowThreadProcessId(next, &process);
        if (process == ours && IsWindowVisible(next) && GetDlgItem(next, IDOK) != nullptr) {
            return next;
        }
    }
    return nullptr;
}

void setsUp(const Journey& journey) {
    const std::wstring command = longWord(L"SETUP_COMMAND");
    const int closesAfter = _wtoi(longWord(L"CLOSES_AFTER").c_str());
    const std::wstring what = longWord(L"SETUP_NAME");
    fs::create_directories(journey.saved);
    journey.start(std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    sleepFor(1500);
    const fs::path away = journey.results / L"Moved away";
    std::error_code error;
    fs::rename(journey.saved, away, error);
    journey.take({300, 300, 600, 500});
    sleepFor(2000);
    DWORD ours = 0;
    GetWindowThreadProcessId(Link::find(Role::App), &ours);
    const snip::Handle app(OpenProcess(SYNCHRONIZE, FALSE, ours));
    const WithoutPaper withoutPaper;
    journey.click(journey.window(L"SnippingPreview", "the preview isn't there"), L"Choose a folder");
    HWND open = nullptr;
    if (!waitUntil([&] { return (open = folderWindowOf(ours)) != nullptr; }, 15000)) {
        throw Missing("the window for choosing a folder doesn't open");
    }
    sleepFor(1500);
    say("      the folder window is open, the app is process %lu\n      %ls\n", ours, command.c_str());

    STARTUPINFOW how{.cb = sizeof how};
    PROCESS_INFORMATION started{};
    std::wstring line = command;
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &started)) {
        throw Missing("setup doesn't start");
    }
    CloseHandle(started.hThread);
    const snip::Handle setup(started.hProcess);
    const ULONGLONG since = GetTickCount64();
    const auto seconds = [&] { return static_cast<double>(GetTickCount64() - since) / 1000; };
    bool isAppThere = true;
    bool isWindowThere = true;
    bool isSetupThere = true;
    int pictures = 0;
    while (isSetupThere && seconds() < 330) {
        sleepFor(200);
        if (isAppThere && WaitForSingleObject(app.get(), 0) == WAIT_OBJECT_0) {
            isAppThere = false;
            say("      %6.1f s: the app has ended\n", seconds());
        }
        if (isWindowThere && (!IsWindow(open) || !IsWindowVisible(open))) {
            isWindowThere = false;
            say("      %6.1f s: the folder window is gone\n", seconds());
        }
        if (WaitForSingleObject(setup.get(), 0) == WAIT_OBJECT_0) {
            isSetupThere = false;
            DWORD code = 0;
            GetExitCodeProcess(setup.get(), &code);
            say("      %6.1f s: setup has ended with %lu\n", seconds(), code);
        }
        constexpr double Moments[]{8, 60, 135, 200, 300};
        if (pictures < 5 && seconds() > Moments[pictures]) {
            say("      %6.1f s: these windows are there\n", seconds());
            tellWindows();
            keepPicture(journey, what + L", after " + std::to_wstring(static_cast<int>(Moments[pictures++])) + L" s");
        }
        if (closesAfter > 0 && isWindowThere && seconds() > closesAfter) {
            say("      %6.1f s: somebody closes the folder window\n", seconds());
            PostMessageW(open, WM_COMMAND, IDCANCEL, 0);
            sleepFor(500);
        }
    }
    if (isSetupThere) {
        say("      %6.1f s: setup is still there\n", seconds());
        tellWindows();
        TerminateProcess(setup.get(), 1);
    }
    sleepFor(5000);
    keepPicture(journey, what + L", at the end");
    HWND const now = Link::find(Role::App);
    DWORD process = 0;
    GetWindowThreadProcessId(now, &process);
    say("      afterwards the app is %s, process %lu\n", now ? "there" : "not there", process);
    std::fflush(nullptr);
    ExitProcess(0);  // the program may be gone, and nothing else is to happen to it
}

void drawsThePointer(const Journey& journey) {
    journey.start(std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    sleepFor(1500);
    const auto snipOver = [&](const char* what) {
        const auto before = journey.filesIn(journey.saved).size();
        glideTo({800, 500});
        sleepFor(1500);
        journey.take({650, 380, 1000, 640});
        const bool isSaved = journey.waitForFiles(before + 1, journey.saved) == before + 1;
        const auto picture = isSaved ? journey.pictureIn(journey.filesIn(journey.saved).back()) : std::nullopt;
        expect(picture && isCutFrom(*picture, {650, 380, 1000, 640}), what);
        sleepFor(500);
    };
    snipOver("the pointer as usual");
    say("      trails: %d\n", SystemParametersInfoW(SPI_SETMOUSETRAILS, 7, nullptr, SPIF_SENDCHANGE));
    snipOver("with pointer trails");
    snipOver("with pointer trails, once more");
    SystemParametersInfoW(SPI_SETMOUSETRAILS, 0, nullptr, SPIF_SENDCHANGE);
    snipOver("and without them again");
    // The largest pointer of Windows' settings
    say("      large: %d\n", SystemParametersInfoW(0x2029, 0, reinterpret_cast<void*>(static_cast<INT_PTR>(256)), SPIF_SENDCHANGE));
    snipOver("with the largest pointer");
    SystemParametersInfoW(SPI_SETMOUSETRAILS, 7, nullptr, SPIF_SENDCHANGE);
    snipOver("with both");
    SystemParametersInfoW(SPI_SETMOUSETRAILS, 0, nullptr, SPIF_SENDCHANGE);
    SystemParametersInfoW(0x2029, 0, reinterpret_cast<void*>(static_cast<INT_PTR>(32)), SPIF_SENDCHANGE);
}

// From S to the view, with a mouse that lies still.
void isQuick(const Journey& journey) {
    std::vector<double> all;
    glideTo({900, 600});
    for (int i = 0; i < 30; ++i) {
        sleepFor(1500);
        key(VK_LWIN, true);
        key(VK_LSHIFT, true);
        sleepFor(100);
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = 'S';
        input.ki.wScan = static_cast<WORD>(MapVirtualKeyW('S', MAPVK_VK_TO_VSC));
        const snip::Time began = snip::now();
        SendInput(1, &input, sizeof input);
        double ms = 0;
        while (seenWindow(L"SnippingView") == nullptr && ms < 5000) {
            ms = std::chrono::duration<double, std::milli>(snip::now() - began).count();
        }
        all.push_back(std::chrono::duration<double, std::milli>(snip::now() - began).count());
        key('S', false);
        key(VK_LSHIFT, false);
        key(VK_LWIN, false);
        sleepFor(400);
        tap(VK_ESCAPE);
    }
    std::ranges::sort(all);
    say("        the view is there: fastest %.1f ms, first quarter %.1f, middle %.1f, third quarter %.1f, slowest %.1f\n", all.front(), all[all.size() / 4],
        all[all.size() / 2], all[all.size() * 3 / 4], all.back());
    (void)journey;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (!longWord(L"SPEED").empty()) {
        return play(argc, argv, {{"How quick it is", isQuick}}, 0);
    }
    if (longWord(L"SETUP_COMMAND").empty()) {
        return play(argc, argv, {{"A pointer that Windows draws itself", drawsThePointer}}, 5);
    }
    return play(argc, argv, {{"Setup while a folder window is open", setsUp}}, 0);
}
