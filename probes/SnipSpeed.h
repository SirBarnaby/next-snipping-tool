#pragma once

#include "Eyes.h"
#include "Hands.h"
#include "win/Clock.h"

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>
#include <vector>

// How long it takes from Win+Shift+S to a dimmed screen, with real keys.
namespace probe {

// From S to a window that can be seen, and to a screen that is dimmed.
struct Speed {
    double window = 0;
    double dimmed = 0;
};
// `isSeen` if pictures of the screen show it. Ours is missing from them, so that it is never in a snip.
// It comes with the screen dimmed already, so that is there with the next picture Windows shows.
inline Speed timeOne(const std::function<bool()>& isThere, bool isSeen) {
    HDC const screen = GetDC(nullptr);
    const Point place{150, 600};  // nothing of either tool ever lies there
    const auto brightness = [&] { return GetGValue(GetPixel(screen, place.x, place.y)); };
    const int bright = brightness();
    key(VK_LWIN, true);
    key(VK_LSHIFT, true);
    sleepFor(100);
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = 'S';
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW('S', MAPVK_VK_TO_VSC));
    const snip::Time began = snip::now();
    const auto since = [&] { return std::chrono::duration<double, std::milli>(snip::now() - began).count(); };
    SendInput(1, &input, sizeof input);
    Speed speed;
    while (since() < 5000 && (speed.window == 0 || speed.dimmed == 0)) {
        if (speed.window == 0 && isThere()) {
            speed.window = since();
        }
        if (!isSeen && speed.window != 0) {
            DwmFlush();
            speed.dimmed = since();
        }
        if (speed.dimmed == 0 && brightness() < bright * 6 / 10) {
            speed.dimmed = since();
        }
    }
    key('S', false);
    key(VK_LSHIFT, false);
    key(VK_LWIN, false);
    ReleaseDC(nullptr, screen);
    sleepFor(600);
    tap(VK_ESCAPE);
    sleepFor(1200);
    return speed;
}

inline bool isOurViewThere() { return seenWindow(L"SnippingView") != nullptr; }

// Says it, in whatever way the program does, and returns the middle one.
template <typename Say>
Speed tellSpeed(const Say& say, const char* whose, std::vector<Speed> all) {
    Speed middle;
    for (const auto& [what, which] : {std::pair{"window there", &Speed::window}, std::pair{"screen dimmed", &Speed::dimmed}}) {
        std::ranges::sort(all, {}, which);
        middle.*which = all[all.size() / 2].*which;
        say("        %-14s %-14s first quarter %.0f ms, middle %.0f ms, slowest %.0f ms\n", whose, what, all[all.size() / 4].*which,
            middle.*which, all.back().*which);
    }
    return middle;
}

}  // namespace probe
