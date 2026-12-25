// The parts of a recording that talk to Windows but need no screen. Shows nothing.

#include "Check.h"
#include "recorder/KeepAwake.h"
#include "recorder/NoticeWindow.h"
#include "win/PcLock.h"
#include "recorder/SleepClock.h"

#include <windows.h>
#include <powrprof.h>
#include <wtsapi32.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using snip::recorder::KeepAwake;
using snip::recorder::NoticeWindow;
using snip::recorder::SleepClock;
using Notice = NoticeWindow::Notice;

namespace {

void handleMessages() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageW(&message);
    }
}

HWND findWindow() {
    HWND found = nullptr;
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND window, LPARAM result) -> BOOL {
            wchar_t name[64]{};
            GetClassNameW(window, name, 64);
            if (std::wstring_view(name) == L"SnipRecordingNotices") {
                *reinterpret_cast<HWND*>(result) = window;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found;
}

void hearsOtherThreads() {
    const DWORD here = GetCurrentThreadId();
    int calls = 0;
    const NoticeWindow window([&](Notice notice) {
        CHECK(notice == Notice::Called);
        CHECK(GetCurrentThreadId() == here);
        ++calls;
    });
    std::jthread([&] {
        window.call();
        window.call();
    }).join();
    CHECK(calls == 0);
    handleMessages();
    CHECK(calls == 2);
}

// The messages are the ones that Windows sends, but only this window gets them.
void hearsWhatWindowsSays() {
    std::vector<Notice> heard;
    const NoticeWindow window([&](Notice notice) { heard.push_back(notice); });
    const HWND handle = findWindow();
    CHECK(handle != nullptr && !IsWindowVisible(handle));
    SendMessageW(handle, WM_POWERBROADCAST, PBT_APMPOWERSTATUSCHANGE, 0);
    SendMessageW(handle, WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0);
    CHECK(heard.empty());
    SendMessageW(handle, WM_POWERBROADCAST, PBT_APMSUSPEND, 0);
    SendMessageW(handle, WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0);
    SendMessageW(handle, WM_WTSSESSION_CHANGE, WTS_CONSOLE_DISCONNECT, 0);
    SendMessageW(handle, WM_DISPLAYCHANGE, 32, MAKELPARAM(1920, 1080));
    CHECK(heard == std::vector({Notice::Sleeping, Notice::Locked, Notice::Locked, Notice::ScreensChanged}));
}

void canGoWhileItIsHeard() {
    int calls = 0;
    std::unique_ptr<NoticeWindow> window;
    window = std::make_unique<NoticeWindow>([&](Notice) {
        ++calls;
        window.reset();
    });
    window->call();
    window->call();
    handleMessages();
    CHECK(calls == 1 && !window);
    CHECK(findWindow() == nullptr);
}

// Only that Windows answers. The PC may be locked while this runs.
void asksWhetherThePcIsLocked() {
    const bool first = snip::isPcLocked();
    std::printf("the PC is %s\n", first ? "locked" : "not locked");
}

void knowsThatThePcIsAwake() {
    const SleepClock clock;
    for (int i = 0; i < 20; ++i) {
        std::this_thread::sleep_for(10ms);
        CHECK(clock.asleep() < 50ms && clock.asleep() > -50ms);
    }
}

void givesTheWakefulnessBack() {
    std::optional<KeepAwake> awake;
    awake.emplace();
    EXECUTION_STATE state = 0;
    CHECK(CallNtPowerInformation(SystemExecutionState, nullptr, 0, &state, sizeof state) == 0);
    CHECK((state & ES_SYSTEM_REQUIRED) != 0 && (state & ES_DISPLAY_REQUIRED) != 0);
    awake.reset();
}

}  // namespace

int main() {
    hearsOtherThreads();
    hearsWhatWindowsSays();
    canGoWhileItIsHeard();
    asksWhetherThePcIsLocked();
    knowsThatThePcIsAwake();
    givesTheWakefulnessBack();
    return checkResult();
}
