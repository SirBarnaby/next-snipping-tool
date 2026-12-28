#include "app/Sounds.h"

#include "win/Registry.h"

#include <windows.h>

#include <mmsystem.h>

#include <string>

namespace snip::app {

namespace {

// With the part of Windows 10 that shows its own snipping bar. Another version may have it elsewhere, and then
// there is no such sound.
constexpr wchar_t Shutter[] = L"\\SystemApps\\MicrosoftWindows.Client.CBS_cw5n1h2txyewy\\ScreenClipping\\Assets\\Sounds\\camerashutter.wav";

constexpr DWORD Quietly = SND_NODEFAULT | SND_SYSTEM;  // no beep instead, and as loud as Windows' own sounds are set

std::wstring windowsFolder() {
    std::wstring folder(MAX_PATH, L'\0');
    folder.resize(GetSystemWindowsDirectoryW(folder.data(), static_cast<UINT>(folder.size())));
    return folder;
}

// "Allow notifications to play sounds" in Windows' settings.
bool mayNotificationsPlay() {
    return readUserNumber(L"Software\\Microsoft\\Windows\\CurrentVersion\\Notifications\\Settings",
                          L"NOC_GLOBAL_SETTING_ALLOW_NOTIFICATION_SOUND")
               .value_or(1) != 0;
}

}  // namespace

void Sounds::play(Sound sound) {
    worker_.add([sound] {
        if (sound == Sound::Shutter) {
            // Until its end, or the notification right after it would cut it off.
            PlaySoundW((windowsFolder() + Shutter).c_str(), nullptr, SND_FILENAME | SND_SYNC | Quietly);
        } else if (mayNotificationsPlay()) {
            PlaySoundW(L"Notification.Default", nullptr, SND_ALIAS | SND_ASYNC | Quietly);
        }
    });
}

}  // namespace snip::app
