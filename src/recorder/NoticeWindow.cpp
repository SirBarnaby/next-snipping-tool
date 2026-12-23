#include "recorder/NoticeWindow.h"

#include "win/Handle.h"

#include <wtsapi32.h>

#include <optional>
#include <utility>

namespace snip::recorder {
namespace {

using Notice = NoticeWindow::Notice;

constexpr UINT CallMessage = WM_APP;

std::optional<Notice> noticeOf(UINT message, WPARAM what) noexcept {
    switch (message) {
        case CallMessage:
            return Notice::Called;
        case WM_DISPLAYCHANGE:
            return Notice::ScreensChanged;
        case WM_POWERBROADCAST:
            return what == PBT_APMSUSPEND ? std::optional(Notice::Sleeping) : std::nullopt;
        case WM_WTSSESSION_CHANGE:
            // Someone else taking over the screen comes to the same as a lock.
            return what == WTS_SESSION_LOCK || what == WTS_CONSOLE_DISCONNECT || what == WTS_REMOTE_DISCONNECT
                       ? std::optional(Notice::Locked)
                       : std::nullopt;
        default:
            return std::nullopt;
    }
}

}  // namespace

bool isPcLocked() noexcept {
    WTSINFOEXW* session = nullptr;
    DWORD size = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx,
                                     reinterpret_cast<LPWSTR*>(&session), &size)) {
        return false;
    }
    const bool locked = session->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
    WTSFreeMemory(session);
    return locked;
}

NoticeWindow::NoticeWindow(std::function<void(Notice)> hear)
    : hear_(std::make_shared<const std::function<void(Notice)>>(std::move(hear))) {
    WNDCLASSEXW description{};
    description.cbSize = sizeof description;
    description.lpfnWndProc = procedure;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = L"SnipRecordingNotices";
    // Fails if it is there already, which is fine.
    RegisterClassExW(&description);
    // Not a message-only window, because those hear nothing about sleep and screens.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, description.lpszClassName, L"", WS_POPUP, 0, 0, 0,
                              0, nullptr, nullptr, description.hInstance, nullptr);
    if (!window_) {
        throwLastError("a window for notices");
    }
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    // Without this a lock looks like an admin prompt, and the last picture stays.
    WTSRegisterSessionNotification(window_, NOTIFY_FOR_THIS_SESSION);
    // PCs with Modern Standby only tell windows that ask.
    sleep_ = RegisterSuspendResumeNotification(window_, DEVICE_NOTIFY_WINDOW_HANDLE);
}

NoticeWindow::~NoticeWindow() {
    if (sleep_) {
        UnregisterSuspendResumeNotification(sleep_);
    }
    WTSUnRegisterSessionNotification(window_);
    SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
    DestroyWindow(window_);
}

void NoticeWindow::call() const noexcept { PostMessageW(window_, CallMessage, 0, 0); }

LRESULT CALLBACK NoticeWindow::procedure(HWND window, UINT message, WPARAM what, LPARAM more) noexcept {
    const auto* const self = reinterpret_cast<const NoticeWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    const std::optional<Notice> notice = self ? noticeOf(message, what) : std::nullopt;
    if (notice) {
        const auto hear = self->hear_;  // stays, whatever becomes of the window in there
        (*hear)(*notice);
    }
    return DefWindowProcW(window, message, what, more);
}

}  // namespace snip::recorder
