#include "Check.h"
#include "OnWindows.h"
#include "win/Clock.h"
#include "win/Redraws.h"

#include <chrono>
#include <cstdio>

using namespace snip;
using namespace std::chrono_literals;

namespace {

void comesWithEveryRedraw() {
    int calls = 0;
    const DWORD thread = GetCurrentThreadId();
    bool isHere = true;
    Redraws redraws([&] {
        ++calls;
        isHere = isHere && GetCurrentThreadId() == thread;
    });
    CHECK(!redraws.isRunning());
    for (int i = 0; i < 5; ++i) {
        test::handleMessages();
    }
    CHECK(calls == 0);

    redraws.start();
    redraws.start();  // once is enough
    const Time start = now();
    CHECK(redraws.isRunning() && test::waitFor([&] { return calls >= 30; }, test::handleMessages));
    std::printf("30 redraws took %.0f ms\n", std::chrono::duration<double, std::milli>(now() - start).count());
    CHECK(isHere);

    redraws.stop();
    calls = 0;
    for (int i = 0; i < 10; ++i) {
        test::handleMessages();
    }
    CHECK(calls == 0 && !redraws.isRunning());
    redraws.start();
    CHECK(test::waitFor([&] { return calls >= 3; }, test::handleMessages));
}

// What waits until something is on the screen for certain counts the calls.
void takesNoTimerForARedraw() {
    int calls = 0;
    Redraws redraws([&] { ++calls; });
    HWND window = nullptr;
    do {
        window = FindWindowExW(HWND_MESSAGE, window, L"SnippingRedraws", nullptr);
    } while (window && GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId());
    CHECK(window != nullptr);
    redraws.start();
    const auto countsATimer = [&] {
        const int before = calls;
        SendMessageW(window, WM_TIMER, 1, 0);
        return calls != before;
    };
    bool isLeftOut = false;
    for (int i = 0; i < 20 && !isLeftOut; ++i) {  // on a busy PC the redraw can be too long ago by now
        const int before = calls;
        CHECK(test::waitFor([&] { return calls != before; }, test::handleMessages));
        isLeftOut = !countsATimer();
    }
    CHECK(isLeftOut);
    Sleep(60);  // but if none has come for so long, it does
    CHECK(countsATimer());
}

// What moves is there at some point, and says so from inside a call.
void canBeStoppedFromInside() {
    int calls = 0;
    std::optional<Redraws> redraws;
    redraws.emplace([&] {
        ++calls;
        redraws->stop();
    });
    redraws->start();
    CHECK(test::waitFor([&] { return calls == 1; }, test::handleMessages));
    for (int i = 0; i < 10; ++i) {
        test::handleMessages();
    }
    CHECK(calls == 1);
    redraws->start();
    redraws.reset();  // in the middle of it
}

}  // namespace

int main() {
    comesWithEveryRedraw();
    takesNoTimerForARedraw();
    canBeStoppedFromInside();
    return test::checkResult();
}
