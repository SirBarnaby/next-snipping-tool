// Does our key listener really get Win+Shift+S and the number keys before Windows does?
//
// It presses keys, so it runs only where nobody works: in Windows Sandbox, or on a machine of
// GitHub's that is thrown away afterwards. Anywhere else it refuses to start. See
// probes/sandbox/README.md. Results go to the console and, if named, to a file.

#include "keys/HotKey.h"
#include "keys/KeyChooser.h"
#include "keys/KeyListener.h"

#include <dwmapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <set>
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

// Windows Server has no tool for snips, so there is nothing to compare with.
bool hasWindowsTool = true;

void key(WORD code, bool down) {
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

// The windows a person could see now, and the one in front.
std::set<std::wstring> visibleWindows() {
    std::set<std::wstring> found;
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
        found.insert(name(window));
    }
    if (HWND front = GetForegroundWindow()) {
        found.insert(L"in front: " + name(front));
    }
    return found;
}

// What a run of keys brings up. Closes it again with Esc.
std::vector<std::wstring> appearsAfter(const std::function<void()>& keys) {
    tap(VK_ESCAPE);
    std::this_thread::sleep_for(500ms);
    const auto before = visibleWindows();
    keys();
    std::set<std::wstring> seen;
    for (int i = 0; i < 15; ++i) {
        std::this_thread::sleep_for(100ms);
        for (const auto& window : visibleWindows()) {
            if (!before.contains(window)) {
                seen.insert(window);
            }
        }
    }
    tap(VK_ESCAPE);
    std::this_thread::sleep_for(300ms);
    for (const auto& window : seen) {
        say("        came up: %ls\n", window.c_str());
    }
    return {seen.begin(), seen.end()};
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
    const DWORD thread = id.get();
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
    PostThreadMessageW(thread, WM_QUIT, 0, 0);
    holder.join();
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
    expect(!appearsAfter(withWin('E', false)).empty(), "Win+E is Windows' own again");
}

}  // namespace

int main(int argc, char** argv) {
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
