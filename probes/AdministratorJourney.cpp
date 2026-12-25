// What happens while a program that runs as administrator is in front. Windows then keeps programs with
// fewer rights from hearing the keys, and ours has only the rights of the person. On GitHub's machine
// everything runs as administrator, so this starts our program with fewer rights.
//
// Most of it only says what Windows does. It fails if something doesn't work that has to.
//
//   AdministratorJourney <folder for the results> <Snipping.exe>

#include "FewerRights.h"
#include "Journey.h"
#include "win/Handle.h"
#include "win/Rights.h"

using namespace probe;
using snip::Handle;
using snip::rightsOf;

namespace {

constexpr wchar_t AskWord[] = L"--may-send-to";
constexpr wchar_t ShowWord[] = L"--show-a-window";
constexpr wchar_t OrdinaryWindow[] = L"ProbeOrdinary";

Handle startAsAPerson(const fs::path& program, const std::wstring& words) {
    Handle started = startWithFewerRights(program.wstring(), words, OrdinaryRights);
    if (!started) {
        say("        Windows says %lu\n", GetLastError());
        throw Missing("a program can't be started with fewer rights");
    }
    return started;
}

fs::path ownProgram() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

// ---- This program once more, with fewer rights

// Windows lets some messages through, but never a key.
int maySendTo(HWND window) { return PostMessageW(window, WM_KEYDOWN, 0, 0) ? 0 : static_cast<int>(GetLastError()); }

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

// Windows' own tool may have come instead. It mustn't stay for whatever is tried next.
void leaveWindowsTool() {
    const auto isThere = [] {
        HWND const tool = FindWindowW(nullptr, L"Screen Snipping");
        return tool && IsWindowVisible(tool);
    };
    (void)waitUntil(isThere, 1500);
    say("        Windows' own tool %s\n", isThere() ? "comes instead" : "doesn't come either");
    for (int i = 0; i < 10 && isThere(); ++i) {
        tap(VK_ESCAPE);
        sleepFor(500);
    }
    if (isThere()) {
        PostMessageW(FindWindowW(nullptr, L"Screen Snipping"), WM_CLOSE, 0, 0);
        sleepFor(1000);
    }
    expect(!isThere(), "Windows' own tool is closed again");
}

struct Heard {
    bool snip = false;
    bool gif = false;
    bool escape = false;  // closes the view that came for a GIF
};
Heard triesTheShortcuts(HWND inFront, const char* who) {
    Heard heard;
    beInFront(inFront);
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    heard.snip = comesUp(L"SnippingView");
    say("        %s in front, Win+Shift+S: %s\n", who, heard.snip ? "our view comes" : "our view doesn't come");
    if (!heard.snip) {
        leaveWindowsTool();
    }
    leaveTheView();
    beInFront(inFront);
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    heard.gif = comesUp(L"SnippingView");
    say("        %s in front, Win+Shift+G: %s\n", who, heard.gif ? "our view comes" : "our view doesn't come");
    if (heard.gif) {
        sleepFor(500);
        tap(VK_ESCAPE);
        heard.escape = waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 2000);
        say("        and Esc %s\n", heard.escape ? "closes it" : "doesn't reach it");
        sleepFor(300);
        say("        after that %s\n", GetForegroundWindow() == inFront ? "the same program is in front again" : "another program is in front");
    }
    leaveTheView();
    return heard;
}

bool isMenuOpen() {
    for (HWND menu = nullptr; (menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr;) {
        if (IsWindowVisible(menu)) {
            return true;
        }
    }
    return false;
}

// Beside it on the screen is still the administrator's window. The taskbar belongs to File Explorer, which
// has all rights on GitHub's machine and lets no icon of ours in. So this does what the taskbar does: it
// comes to the front with the click, with the rights of a person, and tells our program.
void usesTheIcon(const Journey& journey, HWND taskbar) {
    beInFront(taskbar);
    glideTo({1500, 1000});
    PostMessageW(FindWindowW(L"SnippingTray", nullptr), WM_APP, MAKEWPARAM(1500, 1000), MAKELPARAM(WM_CONTEXTMENU, 1));
    (void)waitUntil(isMenuOpen, 3000);
    if (!expect(isMenuOpen(), "a click on our icon opens its menu")) {
        return;
    }
    clickAt(middleOf(lineIn(journey, L"New snip").place));
    if (expect(comesUp(L"SnippingView"), "New snip in it opens the view")) {
        drag({1100, 300}, {1360, 470});  // on the administrator's window
        expect(comesUp(L"SnippingPreview"), "and the snip is taken");
        const auto isOnTheClipboard = [] {  // the card doesn't wait for that
            const auto picture = pictureOnTheClipboard();
            return picture && picture->width() == 260 && picture->height() == 170;
        };
        expect(waitUntil(isOnTheClipboard, 3000), "and is on the clipboard");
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
    const Handle app = startAsAPerson(journey.program(), snip::QuietWord);
    if (!waitUntil([] { return Link::find(Role::App) != nullptr; }, 20000)) {
        throw Missing("the program doesn't start with fewer rights");
    }
    sleepFor(2500);
    const DWORD ours = rightsOf(GetCurrentProcess()).value_or(0);
    const DWORD its = rightsOf(app.get()).value_or(0);
    say("        we have the rights %lX, and the program %lX\n", ours, its);
    expect(its != 0 && its < ours, "the program has fewer rights than we have");

    const WithoutPaper withoutPaper;
    const Handle ordinary = startAsAPerson(ownProgram(), ShowWord);
    HWND const person = journey.window(OrdinaryWindow, "the ordinary window doesn't come");
    const Heard first = triesTheShortcuts(person, "an ordinary program");
    expect(first.snip && first.gif && first.escape, "with an ordinary program in front both shortcuts work, and Esc");
    {
        const Paper sheet({1000, 200, 1700, 700});
        HWND const administrator = FindWindowW(L"ProbePaper", nullptr);
        const Handle asker = startAsAPerson(ownProgram(), std::wstring(AskWord) + L" " + std::to_wstring(reinterpret_cast<std::uintptr_t>(administrator)));
        WaitForSingleObject(asker.get(), 5000);
        DWORD answer = 0;
        GetExitCodeProcess(asker.get(), &answer);
        say("        a program with fewer rights that sends it a key is told %lu\n", answer);
        expect(answer == ERROR_ACCESS_DENIED, "Windows keeps the two apart here, as on a person's PC");
        const Heard second = triesTheShortcuts(administrator, "an administrator's program");
        expect(second.gif && second.escape, "with that one in front Win+Shift+G works, and Esc closes the view");
        usesTheIcon(journey, person);
    }
    PostMessageW(person, WM_CLOSE, 0, 0);
    WaitForSingleObject(ordinary.get(), 5000);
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
