#pragma once

#include "win/Handle.h"

#include <windows.h>

#include <wtsapi32.h>

namespace snip {

[[nodiscard]] inline bool isPcLocked() noexcept {
    wchar_t* memory = nullptr;
    DWORD size = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, &memory, &size)) {
        return false;
    }
    const Owned<wchar_t*, WTSFreeMemory> owned(memory);
    return reinterpret_cast<const WTSINFOEXW*>(owned.get())->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
}

// Whether the screen shows the person's own desktop. It doesn't while the PC is locked or Windows asks for
// an administrator. GDI says all the same that it has read something then.
[[nodiscard]] inline bool isDesktopShown() noexcept {
    const Owned<HDESK, CloseDesktop> shown(OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS));
    return shown && !isPcLocked();
}

}  // namespace snip
