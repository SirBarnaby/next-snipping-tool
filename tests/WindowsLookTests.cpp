// Reads how this Windows is set to look and changes nothing. The watch is tried in a place of its
// own in the user's registry, which is removed again.

#include "Check.h"
#include "OnWindows.h"
#include "win/WindowsLook.h"

#include <cstdio>
#include <string>

using namespace snip;

namespace {

bool isSet(const RegistryWatch& watch, DWORD ms) {
    return WaitForSingleObject(watch.changed(), ms) == WAIT_OBJECT_0;
}

void readsWhatIsSet() {
    CHECK((fromBlueFirst(0xFFD77800) == look::rgb(0x0078D7)));
    const WindowsLook now = readWindowsLook();
    CHECK(now == readWindowsLook());
    CHECK(now.textPercent >= 100 && now.textPercent <= 225);
    CHECK(now.accent.alpha == 255 && now.apps.surface.alpha == 255 && now.windows.surface.alpha == 255);
    std::printf("apps %s, Windows %s, accent #%02X%02X%02X, text %d%%, high contrast %s, animations %s, see-through %s\n",
                now.apps == look::Dark ? "dark" : "light", now.windows == look::Dark ? "dark" : "light",
                now.accent.red, now.accent.green, now.accent.blue, now.textPercent, now.highContrast ? "on" : "off",
                now.animations ? "on" : "off", now.seeThrough ? "on" : "off");
    CHECK(!now.highContrast || !now.seeThrough);
    RegistryWatch watch = watchWindowsLook();
    CHECK(!isSet(watch, 0));
    watch.listenAgain();
    CHECK(!isSet(watch, 0));
}

void hearsOfPlacesOldAndNew() {
    const test::OwnKey own;
    const std::wstring& root = own.name();
    const std::wstring there = root + L"\\There";
    const std::wstring later = root + L"\\Later\\Deeper";
    const auto write = [](const std::wstring& place, DWORD value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, place.c_str(), L"Value", REG_DWORD, &value, sizeof value);
    };
    write(there, 1);
    {
        RegistryWatch watch({there, later});
        CHECK(!isSet(watch, 0));
        write(there, 2);
        CHECK(isSet(watch, 2000));
        watch.listenAgain();
        CHECK(!isSet(watch, 50));

        write(later, 1);  // makes the place, one step after the other
        CHECK(isSet(watch, 2000));
        watch.listenAgain();
        CHECK(!isSet(watch, 50));
        write(later, 2);
        CHECK(isSet(watch, 2000));
        CHECK(readUserNumber(later.c_str(), L"Value") == 2u);
        CHECK(!readUserNumber(later.c_str(), L"Other"));
    }
}

}  // namespace

int main() {
    readsWhatIsSet();
    hearsOfPlacesOldAndNew();
    return snip::test::checkResult();
}
