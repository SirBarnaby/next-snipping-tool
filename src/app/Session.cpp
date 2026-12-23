#include "app/Session.h"

#include "win/Handle.h"

#include <wtsapi32.h>

#include <memory>
#include <utility>

namespace snip::app {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingSession";

struct SessionFreer {
    void operator()(void* memory) const noexcept { WTSFreeMemory(memory); }
};

}  // namespace

bool isLocked() noexcept {
    wchar_t* memory = nullptr;
    DWORD size = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, &memory, &size)) {
        return false;
    }
    const std::unique_ptr<void, SessionFreer> owned(memory);
    return reinterpret_cast<const WTSINFOEXW*>(memory)->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
}

Session::Session(Events events, const std::wstring& apart) : events_(std::move(events)) {
    const std::wstring name = WindowClass + apart;
    WNDCLASSW description{};
    description.lpfnWndProc = onMessage;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = name.c_str();
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    // Never shown, but a real window: message-only ones don't hear that Windows shuts down.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, name.c_str(), L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                              description.hInstance, nullptr);
    if (!window_) {
        throwLastError("a window for the session");
    }
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    WTSRegisterSessionNotification(window_, NOTIFY_FOR_THIS_SESSION);
    // It may have been started again after a fault while the PC is locked.
    set(Locked, isLocked());
}

Session::~Session() {
    WTSUnRegisterSessionNotification(window_);
    DestroyWindow(window_);
}

bool Session::end(const std::wstring& apart) noexcept {
    HWND const window = FindWindowW((WindowClass + apart).c_str(), nullptr);
    return window && PostMessageW(window, WM_CLOSE, 0, 0);
}

LRESULT CALLBACK Session::onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    auto* const self = reinterpret_cast<Session*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    try {
        return self ? self->handle(message, wide, data) : DefWindowProcW(window, message, wide, data);
    } catch (...) {
        return 0;  // nothing may leave a window procedure
    }
}

LRESULT Session::handle(UINT message, WPARAM wide, LPARAM data) {
    switch (message) {
        case WM_WTSSESSION_CHANGE:
            switch (wide) {
                case WTS_SESSION_LOCK: set(Locked, true); break;
                case WTS_SESSION_UNLOCK: set(Locked, false); break;
                case WTS_CONSOLE_DISCONNECT:
                case WTS_REMOTE_DISCONNECT: set(Elsewhere, true); break;
                case WTS_CONSOLE_CONNECT:
                case WTS_REMOTE_CONNECT: set(Elsewhere, false); break;
                default: break;
            }
            return 0;
        case WM_POWERBROADCAST:
            if (wide == PBT_APMSUSPEND) {
                set(Asleep, true);
            } else if (wide == PBT_APMRESUMEAUTOMATIC || wide == PBT_APMRESUMESUSPEND) {
                set(Asleep, false);
            }
            return TRUE;
        case WM_ENDSESSION:
            if (wide) {
                events_.ending();
            }
            return 0;
        case WM_CLOSE: events_.ending(); return 0;
        default: return DefWindowProcW(window_, message, wide, data);
    }
}

void Session::set(Reason reason, bool on) {
    const bool wasAway = reasons_ != 0;
    reasons_ = on ? reasons_ | reason : reasons_ & ~static_cast<unsigned>(reason);
    if (const bool isAway = reasons_ != 0; isAway != wasAway) {
        events_.away(isAway);
    }
}

}  // namespace snip::app
