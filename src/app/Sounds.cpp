#include "app/Sounds.h"

#include "win/Registry.h"

#include <windows.h>

#include <mmsystem.h>

namespace snip::app {

namespace {

// "Allow notifications to play sounds" in Windows' settings.
bool mayNotificationsPlay() {
    return readUserNumber(L"Software\\Microsoft\\Windows\\CurrentVersion\\Notifications\\Settings",
                          L"NOC_GLOBAL_SETTING_ALLOW_NOTIFICATION_SOUND")
               .value_or(1) != 0;
}

}  // namespace

void Sounds::play() {
    worker_.add([] {
        if (mayNotificationsPlay()) {
            // No beep if there is none, and as loud as Windows' own sounds are set
            PlaySoundW(L"Notification.Default", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT | SND_SYSTEM);
        }
    });
}

}  // namespace snip::app
