#include "win/SeenWatch.h"

#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <utility>

namespace snip {

namespace {

// Windows gives the hooks nothing to tell them apart by.
thread_local std::vector<SeenWatch*> waiting;

DWORD cloakOf(HWND window) {
    DWORD cloak = 0;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof cloak);
    return cloak;
}

// Nothing can be seen through it.
bool isSolid(HWND window) {
    if (!IsWindowVisible(window) || IsIconic(window) || cloakOf(window) != 0) {
        return false;
    }
    const auto style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
    if ((style & (WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP)) != 0) {
        return false;
    }
    if ((style & WS_EX_LAYERED) != 0) {
        BYTE alpha = 0;
        DWORD flags = 0;
        if (!GetLayeredWindowAttributes(window, nullptr, &alpha, &flags) || (flags & LWA_COLORKEY) != 0 ||
            ((flags & LWA_ALPHA) != 0 && alpha != 255)) {
            return false;
        }
    }
    RECT unused;
    return GetWindowRgnBox(window, &unused) == ERROR;  // it has no shape of its own
}

RECT placeOf(HWND window) {
    RECT place{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &place, sizeof place))) {
        GetWindowRect(window, &place);
    }
    return place;
}

}  // namespace

bool isSeen(HWND window) {
    if (!IsWindowVisible(window) || (cloakOf(window) & DWM_CLOAKED_SHELL) != 0) {
        return false;  // the second is another desktop
    }
    RECT place{};
    GetWindowRect(window, &place);
    const Owned<HRGN, DeleteObject> left(CreateRectRgnIndirect(&place));
    for (HWND above = GetWindow(window, GW_HWNDPREV); above; above = GetWindow(above, GW_HWNDPREV)) {
        const RECT other = isSolid(above) ? placeOf(above) : RECT{};
        const Owned<HRGN, DeleteObject> covered(CreateRectRgnIndirect(&other));
        if (CombineRgn(left.get(), left.get(), covered.get(), RGN_DIFF) == NULLREGION) {
            return false;
        }
    }
    return true;
}

SeenWatch::SeenWatch(HWND window, std::function<void()> changed) : window_(window), changed_(std::move(changed)) {}

SeenWatch::~SeenWatch() {
    std::erase(waiting, this);
}

void SeenWatch::look() {
    constexpr ULONGLONG OftenEnoughMs = 1000;
    if (GetTickCount64() - lookedAt_ >= OftenEnoughMs) {
        lookNow();
    }
}

void SeenWatch::lookNow() {
    lookedAt_ = GetTickCount64();
    const bool isSeen = snip::isSeen(window_);
    if (isSeen == isSeen_) {
        return;
    }
    isSeen_ = isSeen;
    std::erase(waiting, this);
    hooks_.clear();
    if (!isSeen_) {
        waiting.push_back(this);
        // Another window comes to the front, was moved or made small, goes, shows or hides, or the
        // desktop is another one. A window that moves by itself is noticed with the next of these.
        constexpr std::array Events{std::pair<DWORD, DWORD>{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
                                    std::pair<DWORD, DWORD>{EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND},
                                    std::pair<DWORD, DWORD>{EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
                                    std::pair<DWORD, DWORD>{EVENT_OBJECT_DESTROY, EVENT_OBJECT_REORDER},
                                    std::pair<DWORD, DWORD>{EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}};
        for (const auto& [first, last] : Events) {
            hooks_.emplace_back(SetWinEventHook(first, last, nullptr, onEvent, 0, 0, WINEVENT_OUTOFCONTEXT));
        }
    }
    changed_();
}

void CALLBACK SeenWatch::onEvent(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
    // Most of these are about parts of a window, and nothing gets free by them.
    if (object != OBJID_WINDOW || (window && GetAncestor(window, GA_PARENT) != GetDesktopWindow() && IsWindow(window))) {
        return;
    }
    for (SeenWatch* const each : std::vector(waiting)) {
        if (std::ranges::find(waiting, each) != waiting.end()) {
            each->lookNow();
        }
    }
}

}  // namespace snip
