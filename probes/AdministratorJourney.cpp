// What happens while a program that runs as administrator is in front. Windows then keeps programs with
// fewer rights from hearing the keys, and ours has only the rights of the person. On GitHub's machine
// everything runs as administrator, so this starts our program with fewer rights.
//
// Most of it only says what Windows does. It fails if something doesn't work that has to.
//
//   AdministratorJourney <folder for the results> <Snipping.exe>

#include "Journey.h"
#include "win/Handle.h"

#include <sddl.h>
#include <shellapi.h>

#include <memory>

using namespace probe;
using snip::Handle;

namespace {

constexpr wchar_t AskWord[] = L"--may-send-to";
constexpr wchar_t ShowWord[] = L"--show-a-window";
constexpr wchar_t OrdinaryWindow[] = L"ProbeOrdinary";

DWORD rightsOf(HANDLE process) {
    HANDLE opened = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &opened)) {
        return 0;
    }
    const Handle token(opened);
    alignas(TOKEN_MANDATORY_LABEL) BYTE label[128]{};
    DWORD size = 0;
    if (!GetTokenInformation(token.get(), TokenIntegrityLevel, label, sizeof label, &size)) {
        return 0;
    }
    PSID const level = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(label)->Label.Sid;
    return *GetSidSubAuthority(level, static_cast<DWORD>(*GetSidSubAuthorityCount(level) - 1));
}

// As an ordinary program of a person has them.
Handle startWithFewerRights(const fs::path& program, const std::wstring& words) {
    HANDLE own = nullptr;
    HANDLE copied = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT, &own)) {
        throw Missing("our own rights can't be read");
    }
    const Handle token(own);
    if (!DuplicateTokenEx(token.get(), MAXIMUM_ALLOWED, nullptr, SecurityImpersonation, TokenPrimary, &copied)) {
        throw Missing("our own rights can't be copied");
    }
    const Handle fewer(copied);
    PSID medium = nullptr;
    ConvertStringSidToSidW(L"S-1-16-8192", &medium);
    TOKEN_MANDATORY_LABEL label{.Label = {.Sid = medium, .Attributes = SE_GROUP_INTEGRITY}};
    const BOOL isLower = SetTokenInformation(fewer.get(), TokenIntegrityLevel, &label, sizeof label + GetLengthSid(medium));
    LocalFree(medium);
    std::wstring line = L"\"" + program.wstring() + L"\" " + words;
    STARTUPINFOW how{};
    how.cb = sizeof how;
    PROCESS_INFORMATION started{};
    if (!isLower || !CreateProcessAsUserW(fewer.get(), program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &started)) {
        say("        Windows says %lu\n", GetLastError());
        throw Missing("a program can't be started with fewer rights");
    }
    CloseHandle(started.hThread);
    return Handle(started.hProcess);
}

fs::path ownProgram() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

// ---- This program once more, with fewer rights

int maySendTo(HWND window) { return PostMessageW(window, WM_NULL, 0, 0) ? 0 : static_cast<int>(GetLastError()); }

int showAWindow() {
    WNDCLASSW description{};
    description.lpfnWndProc = [](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
        if (message == WM_DESTROY) {
            PostQuitMessage(0);
        }
        return DefWindowProcW(window, message, wide, data);
    };
    description.hInstance = GetModuleHandleW(nullptr);
    description.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    description.lpszClassName = OrdinaryWindow;
    RegisterClassW(&description);
    CreateWindowExW(WS_EX_TOPMOST, OrdinaryWindow, L"Ordinary", WS_POPUP | WS_VISIBLE, 200, 200, 700, 500, nullptr, nullptr, description.hInstance, nullptr);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        DispatchMessageW(&message);
    }
    return 0;
}

// ---- What a person tries

void beInFront(HWND window) {
    clickAt(middleOf(placeOf(window)));
    if (!waitUntil([&] { return GetForegroundWindow() == window; }, 5000)) {
        throw Missing("the window doesn't come to the front");
    }
    sleepFor(300);
}

bool comesUp(const wchar_t* kind) { return waitUntil([&] { return seenWindow(kind) != nullptr; }, 4000); }

// Whatever is open now. The right button always reaches it.
void leaveTheView() {
    if (seenWindow(L"SnippingView")) {
        glideTo({1000, 800});
        sendMouse(MOUSEEVENTF_RIGHTDOWN);
        sendMouse(MOUSEEVENTF_RIGHTUP);
        (void)waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 3000);
    }
    sleepFor(500);
}

// Windows' own tool may have come instead.
std::wstring kindInFront() {
    wchar_t kind[128]{};
    GetClassNameW(GetForegroundWindow(), kind, 128);
    return kind;
}

struct Heard {
    bool snip = false;
    bool gif = false;
};
Heard triesTheShortcuts(HWND inFront, const char* who) {
    Heard heard;
    beInFront(inFront);
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    heard.snip = comesUp(L"SnippingView");
    say("        %s in front, Win+Shift+S: %s\n", who, heard.snip ? "our view comes" : "our view doesn't come");
    if (!heard.snip) {
        sleepFor(1500);
        say("        in front is now \"%ls\"\n", kindInFront().c_str());
        tap(VK_ESCAPE, 2);
        sleepFor(1000);
    }
    leaveTheView();
    beInFront(inFront);
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    heard.gif = comesUp(L"SnippingView");
    say("        %s in front, Win+Shift+G: %s\n", who, heard.gif ? "our view comes" : "our view doesn't come");
    if (heard.gif) {
        tap(VK_ESCAPE);
        const bool isClosed = waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 2000);
        say("        and Esc %s\n", isClosed ? "closes it" : "doesn't reach it");
    }
    leaveTheView();
    return heard;
}

Rect placeOfTheIcon() {
    NOTIFYICONIDENTIFIER icon{};
    icon.cbSize = sizeof icon;
    icon.hWnd = FindWindowW(L"SnippingTray", nullptr);
    icon.uID = 1;
    RECT place{};
    const HRESULT result = Shell_NotifyIconGetRect(&icon, &place);
    if (FAILED(result)) {
        say("        Windows doesn't say where the icon is: %08lX\n", static_cast<unsigned long>(result));
        throw Missing("the icon isn't in the notification area");
    }
    return {place.left, place.top, place.right, place.bottom};
}
bool isMenuOpen() {
    for (HWND menu = nullptr; (menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr;) {
        if (IsWindowVisible(menu)) {
            return true;
        }
    }
    return false;
}

void usesTheIcon(const Journey& journey, HWND inFront) {
    beInFront(inFront);
    // Hidden behind the arrow, the first click only brings it out.
    for (int i = 0; i < 2 && !isMenuOpen(); ++i) {
        const Rect icon = placeOfTheIcon();
        say("        the icon is at %d, %d to %d, %d\n", icon.left, icon.top, icon.right, icon.bottom);
        clickAt(middleOf(icon));
        (void)waitUntil(isMenuOpen, 2500);
    }
    if (!expect(isMenuOpen(), "a click on our icon opens its menu")) {
        return;
    }
    clickAt(middleOf(lineIn(journey, L"New snip").place));
    if (expect(comesUp(L"SnippingView"), "New snip in it opens the view")) {
        drag({260, 260}, {520, 430});
        expect(comesUp(L"SnippingPreview"), "and the snip is taken");
        const auto picture = pictureOnTheClipboard();
        expect(picture && picture->width() == 260 && picture->height() == 170, "and is on the clipboard");
    }
    leaveTheView();
}

void withFewerRights(const Journey& journey) {
    // What play() has started has all rights. This one takes its place.
    journey.start(snip::EndWord);
    if (!waitUntil([] { return Link::find(Role::App) == nullptr; }, 20000)) {
        throw Missing("the program doesn't end");
    }
    sleepFor(1000);
    const Handle app = startWithFewerRights(journey.program(), snip::QuietWord);
    if (!waitUntil([] { return Link::find(Role::App) != nullptr; }, 20000)) {
        throw Missing("the program doesn't start with fewer rights");
    }
    sleepFor(2500);
    say("        we have the rights %lu, and the program %lu\n", rightsOf(GetCurrentProcess()), rightsOf(app.get()));
    expect(rightsOf(app.get()) < rightsOf(GetCurrentProcess()), "the program has fewer rights than we have");

    const WithoutPaper withoutPaper;
    {
        const Handle ordinary = startWithFewerRights(ownProgram(), ShowWord);
        HWND const window = journey.window(OrdinaryWindow, "the ordinary window doesn't come");
        const Heard heard = triesTheShortcuts(window, "an ordinary program");
        expect(heard.snip && heard.gif, "with an ordinary program in front both shortcuts work");
        PostMessageW(window, WM_CLOSE, 0, 0);
        WaitForSingleObject(ordinary.get(), 5000);
    }
    const Paper administrator({200, 200, 900, 700});
    HWND const window = FindWindowW(L"ProbePaper", nullptr);
    const Handle asker = startWithFewerRights(ownProgram(), std::wstring(AskWord) + L" " + std::to_wstring(reinterpret_cast<std::uintptr_t>(window)));
    WaitForSingleObject(asker.get(), 5000);
    DWORD answer = 0;
    GetExitCodeProcess(asker.get(), &answer);
    say("        a program with fewer rights that sends it a message is told %lu\n", answer);
    expect(answer == ERROR_ACCESS_DENIED, "Windows keeps the two apart here, as on a person's PC");
    (void)triesTheShortcuts(window, "an administrator's program");
    usesTheIcon(journey, window);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc >= 2 && std::wstring_view(argv[1]) == ShowWord) {
        return mayPlayAPerson() ? showAWindow() : 2;
    }
    if (argc == 3 && std::wstring_view(argv[1]) == AskWord) {
        return maySendTo(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(std::wcstoull(argv[2], nullptr, 10))));
    }
    return play(argc, argv, {{"A program that runs as administrator is in front", withFewerRights}}, 0);
}
