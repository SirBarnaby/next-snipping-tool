// Does our key listener really get Win+Shift+S and the number keys before Windows does?
//
// It presses keys, so it runs only where nobody works: in Windows Sandbox, or on a machine of
// GitHub's that is thrown away afterwards. Anywhere else it refuses to start. See
// probes/sandbox/README.md. Results go to the console and, if named, to a file.
//
//   ShortcutTest <file> --owner-agreed <hours>
//
// is for the one thing that neither of them can show: how we get along with Windows 10's own tool.
// It is for a PC whose owner has said yes to it. It waits for so many hours at most until the PC is
// unlocked and nobody has touched it for five minutes. Then it presses a few shortcuts for less than
// a minute, only while a window of its own or Windows' tool is in front, and stops at once when
// someone touches the keyboard or the mouse.

#include "keys/HotKey.h"
#include "keys/KeyChooser.h"
#include "keys/KeyListener.h"

#include <dwmapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using snip::KeyAction;
using snip::keys::KeyListener;
using snip::keys::SilentKey;
using Kind = snip::KeyAction::Kind;

namespace {

std::FILE* report = nullptr;
int failures = 0;

void say(const char* format, ...) {
    for (std::FILE* file : {stdout, report}) {
        if (file) {
            va_list arguments;
            va_start(arguments, format);
            std::vfprintf(file, format, arguments);
            va_end(arguments);
            std::fflush(file);
        }
    }
}

void expect(bool passed, const char* what) {
    failures += passed ? 0 : 1;
    say("  %s  %s\n", passed ? "pass" : "FAIL", what);
}

std::wstring environment(const wchar_t* name) {
    wchar_t value[64]{};
    const DWORD length = GetEnvironmentVariableW(name, value, 64);
    return length < 64 ? value : L"";
}

bool isThrownAwayAfterwards() {
    wchar_t name[64]{};
    DWORD size = 64;
    const bool isSandbox = GetUserNameW(name, &size) && std::wstring(name) == L"WDAGUtilityAccount";
    // GitHub can also run on somebody's own PC, and that one says "self-hosted".
    return isSandbox || (environment(L"GITHUB_ACTIONS") == L"true" && environment(L"RUNNER_ENVIRONMENT") == L"github-hosted");
}

// Empty if Windows doesn't tell, as for programs of an administrator.
std::wstring programOf(HWND window) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
    wchar_t path[MAX_PATH]{};
    DWORD size = MAX_PATH;
    const bool isKnown = handle && QueryFullProcessImageNameW(handle, 0, path, &size);
    if (handle) {
        CloseHandle(handle);
    }
    return isKnown ? path : L"";
}

bool liesIn(const std::wstring& path, const wchar_t* folderInWindows) {
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    const std::wstring folder = std::wstring(windows) + folderInWindows;
    return _wcsnicmp(path.c_str(), folder.c_str(), folder.size()) == 0;
}

// Windows Server has no tool for snips, so there is nothing to compare with.
bool hasWindowsTool = true;

// On a PC that belongs to somebody
class Guest {
public:
    struct SomeoneCame {};

    // False if it didn't get its chance in time.
    [[nodiscard]] bool waitForChance(std::chrono::hours longest) {
        const auto end = std::chrono::steady_clock::now() + longest;
        while (std::chrono::steady_clock::now() < end) {
            LASTINPUTINFO last{.cbSize = sizeof last, .dwTime = 0};
            GetLastInputInfo(&last);
            constexpr DWORD LongEnoughMs = 5 * 60 * 1000;
            if (GetTickCount() - last.dwTime >= LongEnoughMs && isUnlocked()) {
                return true;
            }
            std::this_thread::sleep_for(5s);
        }
        return false;
    }
    // Puts a window of its own in front, which gets every key that nobody else takes.
    void arrive() {
        before_ = GetForegroundWindow();
        std::promise<void> started;
        auto isThere = started.get_future();
        thread_ = std::thread([this, &started] {
            window_ = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"Testing shortcuts for a minute",
                                      WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE, 100, 100, 420, 90, nullptr, nullptr, nullptr, nullptr);
            // Tells what a person does from what this program sends.
            const HHOOK keys = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0);
            const HHOOK mouse = SetWindowsHookExW(WH_MOUSE_LL, onMouse, GetModuleHandleW(nullptr), 0);
            // Windows only lets a program come to the front that has had something to do with the keys.
            send(0xE8, true);  // means nothing to anyone
            send(0xE8, false);
            SetForegroundWindow(window_);
            started.set_value();
            MSG message;
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                DispatchMessageW(&message);
            }
            UnhookWindowsHookEx(mouse);
            UnhookWindowsHookEx(keys);
            DestroyWindow(window_);
        });
        isThere.get();
        std::this_thread::sleep_for(300ms);
    }
    void leave() {
        if (thread_.joinable()) {
            // Whatever may still be held. The first one means nothing, but without it Start would open
            // when Win is let go.
            send(0xE8, true);
            send(0xE8, false);
            for (const WORD code : {WORD{'S'}, WORD{VK_LSHIFT}, WORD{VK_LWIN}}) {
                if (GetAsyncKeyState(code) < 0) {
                    send(code, false);
                }
            }
            std::this_thread::sleep_for(300ms);
            if (isWindowsOwn(GetForegroundWindow())) {  // its tool may still be open
                send(VK_ESCAPE, true);
                send(VK_ESCAPE, false);
                std::this_thread::sleep_for(300ms);
            }
            if (GetForegroundWindow() == window_ && before_) {
                SetForegroundWindow(before_);
            }
            PostThreadMessageW(GetThreadId(thread_.native_handle()), WM_QUIT, 0, 0);
            thread_.join();
        }
    }
    [[nodiscard]] bool isInFront() const { return GetForegroundWindow() == window_; }
    // Before each key. It never lands in a program of the person's.
    void check() const {
        if (someoneCame) {
            throw SomeoneCame{};
        }
        const HWND front = GetForegroundWindow();
        if (front && front != window_ && !isWindowsOwn(front)) {
            say("  another program is in front, so nothing more is pressed\n");
            throw SomeoneCame{};
        }
    }

    inline static std::atomic<bool> someoneCame = false;

private:
    static void send(WORD code, bool down) {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = code;
        input.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (code == VK_LWIN ? KEYEVENTF_EXTENDEDKEY : 0);
        SendInput(1, &input, sizeof input);
    }
    // Windows' snipping tool, its search and Start, all of which lie in one folder.
    static bool isWindowsOwn(HWND window) { return liesIn(programOf(window), L"\\SystemApps\\"); }
    static bool isUnlocked() {
        const HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        wchar_t name[32]{};
        const bool isUsual = desktop && GetUserObjectInformationW(desktop, UOI_NAME, name, sizeof name, nullptr) &&
                             std::wstring(name) == L"Default";
        if (desktop) {
            CloseDesktop(desktop);
        }
        return isUsual;
    }
    static LRESULT CALLBACK onKey(int code, WPARAM message, LPARAM data) {
        if (code == HC_ACTION && (reinterpret_cast<const KBDLLHOOKSTRUCT*>(data)->flags & LLKHF_INJECTED) == 0) {
            someoneCame = true;
        }
        return CallNextHookEx(nullptr, code, message, data);
    }
    static LRESULT CALLBACK onMouse(int code, WPARAM message, LPARAM data) {
        if (code == HC_ACTION && (reinterpret_cast<const MSLLHOOKSTRUCT*>(data)->flags & LLMHF_INJECTED) == 0) {
            someoneCame = true;
        }
        return CallNextHookEx(nullptr, code, message, data);
    }

    HWND before_ = nullptr;
    HWND window_ = nullptr;
    std::thread thread_;
};
Guest* guest = nullptr;  // null where nobody works

void key(WORD code, bool down) {
    if (guest && down) {
        guest->check();
    }
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = code;
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(code, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (code == VK_LWIN || code == VK_RWIN ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &input, sizeof input);
    std::this_thread::sleep_for(30ms);
}
void tap(WORD code) {
    key(code, true);
    key(code, false);
}

// The windows a person could see now, and the one in front, each with the program that it is from.
std::map<std::wstring, std::wstring> visibleWindows() {
    std::map<std::wstring, std::wstring> found;
    const auto name = [](HWND window) {
        wchar_t kind[128]{};
        wchar_t title[128]{};
        GetClassNameW(window, kind, 128);
        GetWindowTextW(window, title, 128);
        return std::wstring(kind) + L" \"" + title + L"\"";
    };
    static std::vector<HWND> windows;
    windows.clear();
    EnumWindows(
        [](HWND window, LPARAM) -> BOOL {
            DWORD cloaked = 0;
            DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
            if (IsWindowVisible(window) && cloaked == 0) {
                windows.push_back(window);
            }
            return TRUE;
        },
        0);
    for (HWND window : windows) {
        found.emplace(name(window), programOf(window));
    }
    if (HWND front = GetForegroundWindow()) {
        found.emplace(L"in front: " + name(front), programOf(front));
    }
    return found;
}

// What a run of keys brings up of Windows, or of Microsoft's apps that come with it. Closes it again
// with Esc. Other programs on somebody's PC open windows whenever they like.
std::vector<std::wstring> appearsAfter(const std::function<void()>& keys) {
    tap(VK_ESCAPE);
    std::this_thread::sleep_for(500ms);
    const auto before = visibleWindows();
    keys();
    std::map<std::wstring, std::wstring> seen;
    for (int i = 0; i < 15; ++i) {
        std::this_thread::sleep_for(100ms);
        for (const auto& [window, program] : visibleWindows()) {
            if (!before.contains(window)) {
                seen.emplace(window, program);
            }
        }
    }
    tap(VK_ESCAPE);
    std::this_thread::sleep_for(300ms);
    std::vector<std::wstring> ofWindows;
    for (const auto& [window, program] : seen) {
        const bool counts = program.empty() || liesIn(program, L"\\") || program.find(L"\\WindowsApps\\Microsoft") != std::wstring::npos;
        say("        came up: %ls, from %ls%s\n", window.c_str(), program.empty() ? L"a program unknown" : program.c_str(),
            counts ? "" : ", which has nothing to do with it");
        if (counts) {
            ofWindows.push_back(window);
        }
    }
    return ofWindows;
}

void winShiftS() {
    key(VK_LWIN, true);
    key(VK_LSHIFT, true);
    tap('S');
    key(VK_LSHIFT, false);
    key(VK_LWIN, false);
}

class Heard {
public:
    std::unique_ptr<KeyListener> listen(SilentKey silent = {}, bool answers = true) {
        auto listener = std::make_unique<KeyListener>(
            [this, answers](KeyAction action, std::uint32_t number) {
                const std::scoped_lock lock(mutex_);
                actions_.push_back(action.kind);
                if (answers && current_) {
                    current_->answer(number);
                }
            },
            [this] { ++timesStuck_; }, silent);
        current_ = listener.get();
        listener->setReady(true);
        return listener;
    }
    int count(Kind kind) {
        const std::scoped_lock lock(mutex_);
        return static_cast<int>(std::count(actions_.begin(), actions_.end(), kind));
    }
    int timesStuck() const { return timesStuck_; }
    void clear() {
        const std::scoped_lock lock(mutex_);
        actions_.clear();
    }

private:
    std::mutex mutex_;
    std::vector<Kind> actions_;
    KeyListener* current_ = nullptr;
    std::atomic<int> timesStuck_ = 0;
};

void testShortcut() {
    say("Without the listener (control)\n");
    hasWindowsTool = !appearsAfter(winShiftS).empty();
    say("  info  Win+Shift+S brings up %s\n", hasWindowsTool ? "Windows' own tool" : "nothing here, so Windows has no tool for it");

    say("With the listener\n");
    Heard heard;
    {
        const auto listener = heard.listen();
        expect(appearsAfter(winShiftS).empty(), "Win+Shift+S brings up nothing of Windows");
        expect(heard.count(Kind::Snip) == 1, "and is heard once");
        for (int i = 0; i < 20; ++i) {
            winShiftS();
        }
        expect(heard.count(Kind::Snip) == 21, "20 more are all heard");
        expect(!appearsAfter([] {
                    key(VK_LWIN, true);
                    tap('S');
                    key(VK_LWIN, false);
                }).empty(),
               "Win+S still opens search");
    }
    say("After the listener has ended\n");
    if (hasWindowsTool) {
        expect(!appearsAfter(winShiftS).empty(), "Win+Shift+S is Windows' own again");
    }
}

void testStart() {
    say("Does Start stay closed? One line for each way to keep it closed\n");
    struct Way {
        const char* name;
        SilentKey silent;
    };
    for (const Way& way : {Way{"0xE8 pressed and let go", {0xE8, true}}, Way{"0xE8 only let go", {0xE8, false}},
                           Way{"0xFF only let go", {0xFF, false}}}) {
        Heard heard;
        const auto listener = heard.listen(way.silent);
        int opened = 0;
        for (int run = 0; run < 3; ++run) {
            opened += appearsAfter(winShiftS).empty() ? 0 : 1;  // Shift let go first
            opened += appearsAfter([] {                          // Win let go first
                          key(VK_LWIN, true);
                          key(VK_LSHIFT, true);
                          tap('S');
                          key(VK_LWIN, false);
                          key(VK_LSHIFT, false);
                      }).empty()
                          ? 0
                          : 1;
            opened += appearsAfter([] {  // Shift pressed first
                          key(VK_LSHIFT, true);
                          key(VK_LWIN, true);
                          tap('S');
                          key(VK_LSHIFT, false);
                          key(VK_LWIN, false);
                      }).empty()
                          ? 0
                          : 1;
        }
        say("  %s  %s: something opened in %d of 9\n", opened == 0 ? "pass" : "FAIL", way.name, opened);
        failures += opened != 0 && way.silent.key == 0xE8 && way.silent.press ? 1 : 0;
    }
}

void testKeysWhileChoosing() {
    say("While an area is being chosen, with Win+Shift held\n");
    Heard heard;
    const auto listener = heard.listen();
    const auto withWinShift = [](WORD code) {
        return [code] {
            key(VK_LWIN, true);
            key(VK_LSHIFT, true);
            tap(code);
            key(VK_LSHIFT, false);
            key(VK_LWIN, false);
        };
    };
    say("  first without, to see what Windows does with them\n");
    (void)appearsAfter(withWinShift('1'));
    (void)appearsAfter([] {
        key(VK_LWIN, true);
        tap(VK_TAB);
        key(VK_LWIN, false);
    });
    listener->setOpen(true);
    heard.clear();
    for (WORD code = '0'; code <= '9'; ++code) {
        expect(appearsAfter(withWinShift(code)).empty(), "a number brings up nothing of Windows");
    }
    expect(heard.count(Kind::Folder) == 10, "all ten numbers are heard");
    expect(appearsAfter(withWinShift('E')).empty() && heard.count(Kind::ExplorerFolder) == 1, "E");
    expect(appearsAfter(withWinShift(VK_TAB)).empty() && heard.count(Kind::Panel) == 1, "Tab");
    heard.clear();
    for (WORD code = VK_NUMPAD0; code <= VK_NUMPAD9; ++code) {
        withWinShift(code)();
    }
    say("  info  number pad with Win+Shift held: %d of 10 heard\n", heard.count(Kind::Folder));
}

void testHangingView() {
    say("When the view stops answering\n");
    Heard heard;
    const auto listener = heard.listen({}, false);
    listener->setOpen(true);
    tap('Q');
    std::this_thread::sleep_for(700ms);
    heard.clear();
    tap('Q');
    expect(heard.count(Kind::Unused) == 0, "typing goes through again after half a second");
    if (hasWindowsTool) {
        expect(!appearsAfter(winShiftS).empty(), "and Win+Shift+S brings up Windows' own tool");
    }
    std::this_thread::sleep_for(3s);
    expect(heard.timesStuck() == 1, "and the program is told once to start itself again");
}

void testOwnShortcuts() {
    say("The app's own shortcuts\n");
    std::atomic<int> pressed = 0;
    std::promise<DWORD> started;
    auto id = started.get_future();
    std::atomic<int> taken = 0;
    std::thread holder([&] {
        // Those that the app asks for after a new install
        const snip::Settings fresh;
        std::vector<std::unique_ptr<snip::keys::HotKey>> keys;
        for (const auto which : {&snip::Settings::pinKeys, &snip::Settings::saveKeys, &snip::Settings::gifKeys}) {
            keys.push_back(std::make_unique<snip::keys::HotKey>(fresh.*which, [&] { ++pressed; }));
            taken += keys.back()->isOurs() ? 0 : 1;
        }
        started.set_value(GetCurrentThreadId());
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            DispatchMessageW(&message);
        }
    });
    // Also if somebody comes and the rest is left out.
    struct End {
        std::thread& holder;
        DWORD thread;
        ~End() {
            PostThreadMessageW(thread, WM_QUIT, 0, 0);
            holder.join();
        }
    } const end{holder, id.get()};
    expect(taken == 0, "Windows gives all three to the app");
    const auto brought = appearsAfter([] {
        for (const WORD code : {WORD{'D'}, WORD{'F'}, WORD{'G'}}) {
            key(VK_LWIN, true);
            key(VK_LSHIFT, true);
            tap(code);
            key(VK_LSHIFT, false);
            key(VK_LWIN, false);
        }
    });
    expect(pressed == 3, "Win+Shift+D, F and G are each heard once");
    expect(brought.empty(), "and bring up nothing of Windows, nor Start");
}

// A window in front that waits for new keys, as the settings window does.
class Choosing {
public:
    Choosing() {
        std::promise<DWORD> started;
        auto id = started.get_future();
        thread_ = std::thread([this, &started] {
            const HWND window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"New keys", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100,
                                                400, 200, nullptr, nullptr, nullptr, nullptr);
            SetForegroundWindow(window);
            {
                const snip::keys::KeyChooser chooser([this](std::optional<snip::Shortcut> keys) {
                    const std::scoped_lock lock(mutex_);
                    chosen_.push_back(keys ? snip::keysOf(*keys) : L"nothing");
                });
                started.set_value(GetCurrentThreadId());
                MSG message;
                while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                    DispatchMessageW(&message);
                }
            }
            DestroyWindow(window);
        });
        id_ = id.get();
        std::this_thread::sleep_for(300ms);
    }
    ~Choosing() {
        PostThreadMessageW(id_, WM_QUIT, 0, 0);
        thread_.join();
    }
    std::vector<std::wstring> take() {
        const std::scoped_lock lock(mutex_);
        return std::exchange(chosen_, {});
    }

private:
    std::mutex mutex_;
    std::vector<std::wstring> chosen_;
    std::thread thread_;
    DWORD id_ = 0;
};

void testNewKeys() {
    say("While new keys are chosen in the settings\n");
    const auto withWin = [](WORD code, bool shift) {
        return [code, shift] {
            key(VK_LWIN, true);
            if (shift) {
                key(VK_LSHIFT, true);
            }
            tap(code);
            if (shift) {
                key(VK_LSHIFT, false);
            }
            key(VK_LWIN, false);
        };
    };
    {
        tap(VK_ESCAPE);  // Windows lets whoever had the last key put a window in front
        Choosing choosing;
        withWin('D', true)();
        expect(choosing.take() == std::vector<std::wstring>{L"Win+Shift+D"}, "Win+Shift+D is chosen, once");
        withWin('E', false)();
        std::this_thread::sleep_for(1500ms);
        expect(choosing.take() == std::vector<std::wstring>{L"Win+E"} && !FindWindowW(L"CabinetWClass", nullptr),
               "Win+E is heard and opens nothing");
        withWin('S', true)();
        expect(choosing.take() == std::vector<std::wstring>{L"Win+Shift+S"}, "so is Win+Shift+S");
        expect(visibleWindows().contains(L"in front: Static \"New keys\""), "and Start stays closed");
        tap(VK_ESCAPE);
        expect(choosing.take() == std::vector<std::wstring>{L"nothing"}, "Esc ends it");
    }
    // The window of File Explorer that this opens would lie in the way of whatever comes next.
    const auto explorers = [] {
        std::vector<HWND> windows;
        for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"CabinetWClass", nullptr)) != nullptr;) {
            windows.push_back(window);
        }
        return windows;
    };
    const std::vector<HWND> before = explorers();
    expect(!appearsAfter(withWin('E', false)).empty(), "Win+E is Windows' own again");
    for (HWND const window : explorers()) {
        if (std::ranges::find(before, window) == before.end()) {
            PostMessageW(window, WM_CLOSE, 0, 0);
        }
    }
}

// Only what Sandbox and GitHub can't show. The number keys are left out, because without us they
// would start whatever is in the person's taskbar.
int testAsAGuest(std::chrono::hours longest) {
    Guest visitor;
    say("waiting until nobody has touched the PC for five minutes\n");
    if (!visitor.waitForChance(longest)) {
        say("the PC was in use all the time, so nothing was tried\ndone\n");
        return 3;
    }
    visitor.arrive();
    guest = &visitor;
    int result = 0;
    try {
        if (!visitor.isInFront()) {
            say("Windows doesn't let the test come to the front\n");
            throw Guest::SomeoneCame{};
        }
        testShortcut();
        say("Does Start stay closed?\n");
        {
            Heard heard;
            const auto listener = heard.listen();
            expect(appearsAfter(winShiftS).empty(), "with Shift let go first");
            expect(appearsAfter([] {
                       key(VK_LSHIFT, true);
                       key(VK_LWIN, true);
                       tap('S');
                       key(VK_LWIN, false);
                       key(VK_LSHIFT, false);
                   }).empty(),
                   "with Win let go first");
        }
        testOwnShortcuts();
        testHangingView();
    } catch (const Guest::SomeoneCame&) {
        say("stopped, because someone is using the PC\n");
        result = 3;
    } catch (const std::exception& error) {
        say("stopped: %s\n", error.what());
        ++failures;
    }
    visitor.leave();
    guest = nullptr;
    say("%d failed\ndone\n", failures);
    return result != 0 ? result : failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[2]) == "--owner-agreed") {
        fopen_s(&report, argv[1], "w");
        const int result = testAsAGuest(std::chrono::hours(std::atoi(argv[3])));
        if (report) {
            std::fclose(report);
        }
        return result;
    }
    if (!isThrownAwayAfterwards()) {
        std::fputs("This presses keys, so it runs only in Windows Sandbox or on a machine of GitHub's.\n", stderr);
        return 2;
    }
    if (argc > 1) {
        fopen_s(&report, argv[1], "w");
    }
    std::this_thread::sleep_for(3s);  // the desktop is still starting
    try {
        testShortcut();
        testStart();
        testKeysWhileChoosing();
        testHangingView();
        testOwnShortcuts();
        testNewKeys();
    } catch (const std::exception& error) {
        say("stopped: %s\n", error.what());
        ++failures;
    }
    say("%d failed\ndone\n", failures);
    if (report) {
        std::fclose(report);
    }
    return failures == 0 ? 0 : 1;
}
