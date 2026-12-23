#include "app/Session.h"

#include "win/HiddenWindow.h"

#include <wtsapi32.h>

#include <cstring>
#include <memory>
#include <utility>

namespace snip::app {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingSession";

}  // namespace

bool isLocked() noexcept {
    wchar_t* memory = nullptr;
    DWORD size = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, &memory, &size)) {
        return false;
    }
    const Owned<wchar_t*, WTSFreeMemory> owned(memory);
    return reinterpret_cast<const WTSINFOEXW*>(owned.get())->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
}

Session::Session(Events events, const std::wstring& apart)
    : events_(std::move(events)),
      // A message-only window wouldn't hear that Windows shuts down.
      window_(makeHiddenWindow(WindowClass + apart, windowProcOf<Session, &Session::handle>, this, Hears::Broadcasts)) {
    WTSRegisterSessionNotification(window_, NOTIFY_FOR_THIS_SESSION);
    // Windows says at once how it is now.
    screen_.reset(RegisterPowerSettingNotification(window_, &GUID_SESSION_DISPLAY_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE));
    // It may have been started again after a fault while the PC is locked.
    set(Locked, isLocked());
}

Session::~Session() {
    screen_.reset();
    WTSUnRegisterSessionNotification(window_);
    DestroyWindow(window_);
}

bool Session::end(const std::wstring& apart) noexcept {
    HWND const window = FindWindowW((WindowClass + apart).c_str(), nullptr);
    return window && PostMessageW(window, WM_CLOSE, 0, 0);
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
            } else if (wide == PBT_POWERSETTINGCHANGE && events_.screenOff) {
                const auto& setting = *reinterpret_cast<const POWERBROADCAST_SETTING*>(data);
                if (setting.PowerSetting == GUID_SESSION_DISPLAY_STATUS && setting.DataLength == sizeof(DWORD)) {
                    DWORD status = PowerMonitorOn;
                    std::memcpy(&status, setting.Data, sizeof status);
                    events_.screenOff(status == PowerMonitorOff);
                }
            }
            return TRUE;
        case WM_ENDSESSION:
            if (wide) {
                events_.ending();
            }
            return 0;
        case WM_CLOSE: events_.closing ? events_.closing() : events_.ending(); return 0;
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
