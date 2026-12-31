#pragma once

#include "core/Rect.h"
#include "win/Clock.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <thread>

// Real keys and a real mouse, for the probes that play a person. Only for a machine on which nobody
// works, see mayPlayAPerson().
namespace probe {

using snip::Point;
using snip::Rect;

inline std::wstring environment(const wchar_t* name) {
    wchar_t value[64]{};
    const DWORD length = GetEnvironmentVariableW(name, value, 64);
    return length < 64 ? value : L"";
}

// Windows Sandbox, or a machine of GitHub's that is thrown away afterwards. GitHub can also run on
// somebody's own PC, and that one says "self-hosted".
inline bool mayPlayAPerson() {
    wchar_t name[64]{};
    DWORD size = 64;
    const bool isSandbox = GetUserNameW(name, &size) && std::wstring(name) == L"WDAGUtilityAccount";
    return isSandbox || (environment(L"GITHUB_ACTIONS") == L"true" && environment(L"RUNNER_ENVIRONMENT") == L"github-hosted");
}

inline void sleepFor(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// ---- the keys

inline void key(WORD code, bool down) {
    const bool isExtended = code == VK_LWIN || (code >= VK_PRIOR && code <= VK_DOWN) || code == VK_DELETE;
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = code;
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(code, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (isExtended ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &input, sizeof input);
    sleepFor(30);
}
inline void tap(WORD code, int times = 1) {
    for (int i = 0; i < times; ++i) {
        key(code, true);
        key(code, false);
    }
}
// Such as {VK_LWIN, VK_LSHIFT} with 'G'.
inline void tapWith(std::initializer_list<WORD> held, WORD code, int times = 1) {
    for (const WORD each : held) {
        key(each, true);
    }
    tap(code, times);
    for (auto each = std::rbegin(held); each != std::rend(held); ++each) {
        key(*each, false);
    }
}
inline void write(const std::wstring& words) {
    for (const wchar_t letter : words) {
        for (const DWORD up : {DWORD{0}, DWORD{KEYEVENTF_KEYUP}}) {
            INPUT input{};
            input.type = INPUT_KEYBOARD;
            input.ki.wScan = letter;
            input.ki.dwFlags = KEYEVENTF_UNICODE | up;
            SendInput(1, &input, sizeof input);
        }
        sleepFor(20);
    }
}

// ---- the mouse

inline void sendMouse(DWORD what, Point at = {}, int wheel = 0) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = what;
    input.mi.mouseData = static_cast<DWORD>(wheel);
    if ((what & MOUSEEVENTF_ABSOLUTE) != 0) {
        // Of all screens together
        const auto part = [](int place, int size) { return static_cast<LONG>((static_cast<long long>(place) * 65536 + 32768) / size); };
        input.mi.dwFlags |= MOUSEEVENTF_VIRTUALDESK;
        input.mi.dx = part(at.x - GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_CXVIRTUALSCREEN));
        input.mi.dy = part(at.y - GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
    }
    SendInput(1, &input, sizeof input);
}
inline void moveTo(Point at) { sendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, at); }
inline Point pointerNow() {
    POINT at{};
    GetCursorPos(&at);
    return {at.x, at.y};
}
// As a hand does it, and not from one place to the other at once.
inline void glideTo(Point to, int ms = 250) {
    const Point from = pointerNow();
    const int steps = std::max(ms / 10, 1);
    for (int i = 1; i <= steps; ++i) {
        moveTo({from.x + (to.x - from.x) * i / steps, from.y + (to.y - from.y) * i / steps});
        sleepFor(10);
    }
}
inline void press() {
    sendMouse(MOUSEEVENTF_LEFTDOWN);
    sleepFor(60);
}
inline void letGo() {
    sendMouse(MOUSEEVENTF_LEFTUP);
    sleepFor(60);
}
inline void clickAt(Point at) {
    glideTo(at);
    press();
    letGo();
}
// As Windows itself plays a finger, for a machine without a screen for that. False if it can't.
inline bool tapWithAFinger(Point at) {
    static const bool isReady = InitializeTouchInjection(1, TOUCH_FEEDBACK_NONE) != FALSE;
    POINTER_TOUCH_INFO finger{};
    finger.pointerInfo.pointerType = PT_TOUCH;
    finger.pointerInfo.ptPixelLocation = {at.x, at.y};
    finger.pointerInfo.pointerFlags = POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
    finger.touchMask = TOUCH_MASK_CONTACTAREA;
    finger.rcContact = {at.x - 2, at.y - 2, at.x + 2, at.y + 2};
    const bool isDown = isReady && InjectTouchInput(1, &finger) != FALSE;
    sleepFor(60);
    finger.pointerInfo.pointerFlags = POINTER_FLAG_UP;
    return isDown && InjectTouchInput(1, &finger) != FALSE;
}
inline Point middleOf(const Rect& area) { return {(area.left + area.right) / 2, (area.top + area.bottom) / 2}; }
inline void drag(Point from, Point to, int ms = 400) {
    glideTo(from);
    press();
    glideTo(to, ms);
    letGo();
}

}  // namespace probe
