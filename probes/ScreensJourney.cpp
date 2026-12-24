// Two screens at different scalings: areas on the second one, areas across both, the whole screen, and
// where the bar, the card and a pin come up.
//
//   ScreensJourney <folder> <Snipping.exe>
//
// It presses keys, moves the mouse and uses the clipboard, so it runs only in Windows Sandbox or on a
// machine of GitHub's that is thrown away afterwards. Anywhere else it refuses to start.

#include "Journey.h"

#include "files/Png.h"

#include <shellscalingapi.h>

#include <string>
#include <vector>

using namespace probe;

namespace {

struct Screen {
    Rect place;
    Rect work;
    UINT dpi = 96;
    bool isMain = false;
};
std::vector<Screen> screens() {
    std::vector<Screen> all;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
        MONITORINFO about{.cbSize = sizeof about};
        GetMonitorInfoW(monitor, &about);
        UINT dpi = 96;
        UINT same = 96;
        GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpi, &same);
        reinterpret_cast<std::vector<Screen>*>(data)->push_back({snip::capture::toRect(about.rcMonitor), snip::capture::toRect(about.rcWork), dpi, (about.dwFlags & MONITORINFOF_PRIMARY) != 0});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&all));
    return all;
}
Screen theOther() {
    for (const Screen& each : screens()) {
        if (!each.isMain) {
            return each;
        }
    }
    throw Missing("there is no second screen");
}
Screen theMain() {
    for (const Screen& each : screens()) {
        if (each.isMain) {
            return each;
        }
    }
    throw Missing("there is no main screen");
}
void tell(const char* what, const Rect& place) {
    say("        %-34s %d, %d to %d, %d (%d x %d)\n", what, place.left, place.top, place.right, place.bottom, place.width(), place.height());
}

// Beside the main screen, on the side that the environment says.
void placeTheOther() {
    wchar_t side[16]{};
    GetEnvironmentVariableW(L"SECOND", side, 16);
    DEVMODEW usual{};
    usual.dmSize = sizeof usual;
    usual.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    usual.dmPelsWidth = 1920;
    usual.dmPelsHeight = 1080;
    say("the main screen: %ld\n", ChangeDisplaySettingsExW(nullptr, &usual, nullptr, 0, nullptr));
    Sleep(2000);
    DISPLAY_DEVICEW device{.cb = sizeof device};
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i) {
        if ((device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == 0 || (device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0) {
            continue;
        }
        DEVMODEW mode{};
        mode.dmSize = sizeof mode;
        EnumDisplaySettingsExW(device.DeviceName, ENUM_CURRENT_SETTINGS, &mode, 0);
        mode.dmFields = DM_POSITION;
        mode.dmPosition = {std::wstring_view(side) == L"left" ? -static_cast<LONG>(mode.dmPelsWidth) : 1920, 0};
        say("the second screen: %ld\n", ChangeDisplaySettingsExW(device.DeviceName, &mode, nullptr, 0, nullptr));
    }
    Sleep(2000);
}

void tellWindows(const char* when) {
    say("      %s\n", when);
    EnumWindows([](HWND window, LPARAM) -> BOOL {
        wchar_t kind[80]{};
        GetClassNameW(window, kind, 80);
        DWORD cloaked = 0;
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        if (std::wstring_view(kind).starts_with(L"Snipping") && IsWindowVisible(window) && cloaked == 0) {
            char words[120]{};
            std::snprintf(words, sizeof words, "%ls at %u dpi", kind, GetDpiForWindow(window));
            tell(words, placeOf(window));
        }
        return TRUE;
    }, 0);
}
void keepPicture(const Journey& journey, const wchar_t* name) {
    static int number = 0;
    (void)snip::files::writeNew((journey.results / (std::to_wstring(++number) + L" " + name + L".png")).wstring(), snip::files::toPng(pictureOfTheScreen()));
}
bool isInside(const Rect& inner, const Rect& outer) {
    return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right && inner.bottom <= outer.bottom;
}

bool takes(const Journey& journey, const Rect& area, const char* what) {
    const auto before = journey.filesIn(journey.saved).size();
    tell("taking", area);
    journey.take(area, 600);
    if (!expect(journey.waitForFiles(before + 1, journey.saved, 8000) == before + 1, what)) {
        return false;
    }
    const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
    return expect(picture && isCutFrom(*picture, area), "and it is exactly what was there");
}

void looks(const Journey&) {
    for (const Screen& each : screens()) {
        char words[60]{};
        std::snprintf(words, sizeof words, "%s screen at %u dpi", each.isMain ? "main" : "second", each.dpi);
        tell(words, each.place);
    }
}
void onTheSecond(const Journey& journey) {
    journey.start(std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    sleepFor(1000);
    const Screen other = theOther();
    glideTo(middleOf(other.place));
    takes(journey, {other.place.left + 300, 300, other.place.left + 901, 701}, "an area on the second screen is saved");
    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(800);
    tellWindows("after a snip on the second screen");
    keepPicture(journey, L"card after a snip on the second screen");
    expect(isInside(placeOf(card), other.work) || isInside(placeOf(card), theMain().work), "the preview is whole on one screen");
    const Screen& on = isInside(placeOf(card), other.work) ? other : theMain();
    expect(GetDpiForWindow(card) == on.dpi, "and at the scaling of that one");
    // To the last pixel in each corner.
    takes(journey, {other.place.left, other.place.top, other.place.left + 333, other.place.top + 222}, "the upper left corner of the second screen is saved");
    // The pointer gets no further than the last pixel, which belongs to the snip then.
    const Rect area{other.place.right - 640, other.place.top + 20, other.place.right, other.place.top + 420};
    const auto before = journey.filesIn(journey.saved).size();
    journey.take({area.left, area.top, area.right - 1, area.bottom}, 600);
    expect(journey.waitForFiles(before + 1, journey.saved, 8000) == before + 1, "up to its right edge");
    const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
    expect(picture && isCutFrom(*picture, area), "and the last pixel is in it");
}
void acrossBoth(const Journey& journey) {
    const Screen other = theOther();
    const int edge = other.place.left < 0 ? 0 : other.place.left;
    takes(journey, {edge - 303, 300, edge + 405, 702}, "an area across both screens is saved");
    tellWindows("after a snip across both");
    keepPicture(journey, L"after a snip across both");
    const auto picture = pictureOnTheClipboard();
    expect(picture && isCutFrom(*picture, {edge - 303, 300, edge + 405, 702}), "and it is on the clipboard too");
}
void theView(const Journey& journey, bool isOnOther) {
    const Screen at = isOnOther ? theOther() : theMain();
    glideTo(middleOf(at.place));
    sleepFor(300);
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    sleepFor(800);
    HWND view = nullptr;  // each screen has one of its own
    while ((view = FindWindowExW(nullptr, view, L"SnippingView", nullptr)) != nullptr && !isInside(placeOf(view), at.place)) {
    }
    tellWindows(isOnOther ? "the view, with the pointer on the second screen" : "the view, with the pointer on the main screen");
    keepPicture(journey, isOnOther ? L"view with the pointer on the second screen" : L"view with the pointer on the main screen");
    if (const auto button = journey.reader.find(view, UIA_ButtonControlTypeId, L"Full screen snip")) {
        tell("the button for the whole screen", button->place);
        expect(isInside(button->place, at.place), "the bar is on the screen with the pointer");
        const auto before = journey.filesIn(journey.saved).size();
        clickAt(middleOf(button->place));
        if (expect(journey.waitForFiles(before + 1, journey.saved) == before + 1, "the whole screen is saved")) {
            const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
            say("        it is %u x %u\n", picture ? picture->width() : 0, picture ? picture->height() : 0);
            if (isOnOther) {  // the taskbar is only on the main screen
                expect(picture && isCutFrom(*picture, at.place), "and nothing of ours or the pointer is in it");
            }
        }
    } else {
        expect(false, "the bar has its button for the whole screen");
        tap(VK_ESCAPE);
    }
    sleepFor(1500);
}
void aPin(const Journey& journey) {
    const Screen other = theOther();
    const Rect area{other.place.left + 500, 400, other.place.left + 901, 701};
    takes(journey, area, "a snip to pin is saved");
    sleepFor(500);
    journey.click(journey.window(L"SnippingPreview", "the preview doesn't come"), L"Pin");
    sleepFor(1500);
    tellWindows("after Pin");
    keepPicture(journey, L"pin on the second screen");
    HWND pin = nullptr;
    for (const wchar_t* kind : {L"SnippingPin", L"SnippingPinWindow", L"SnippingPinned"}) {
        pin = pin ? pin : seenWindow(kind);
    }
    if (!expect(pin != nullptr, "the pin is there")) {
        return;
    }
    const Rect first = placeOf(pin);
    const Point from = middleOf(first);
    drag(from, {theMain().place.left + 800, 500}, 900);
    sleepFor(1000);
    tellWindows("after dragging it to the main screen");
    keepPicture(journey, L"pin on the main screen");
    const Rect then = placeOf(pin);
    expect(isInside(then, theMain().place), "a pin can be dragged to the other screen");
    // Only its frame goes with the scaling.
    const auto isAsLarge = [&](const Rect& place) {
        const int frame = place.width() - area.width();
        return frame > 0 && frame < 20 && place.height() - area.height() == frame;
    };
    expect(isAsLarge(first) && isAsLarge(then), "and its picture is as large as the snip on both");
}

// What others do with the pointer on a screen for which Windows draws it into the picture itself.
void howOthersDoIt(const Journey& journey) {
    journey.start(snip::EndWord);
    (void)waitUntil([] { return Link::find(Role::App) == nullptr; }, 20000);
    sleepFor(1000);
    for (const Screen& each : {theOther(), theMain()}) {
        const Point at = middleOf(each.place);
        const Rect area{at.x - 100, at.y - 100, at.x + 101, at.y + 101};
        glideTo(at);
        sleepFor(500);
        Image plain(static_cast<std::uint32_t>(area.width()), static_cast<std::uint32_t>(area.height()));
        HDC const screen = GetDC(nullptr);
        HDC const memory = CreateCompatibleDC(screen);
        HBITMAP const bitmap = CreateCompatibleBitmap(screen, area.width(), area.height());
        HGDIOBJ const before = SelectObject(memory, bitmap);
        BitBlt(memory, 0, 0, area.width(), area.height(), screen, area.left, area.top, SRCCOPY);
        SelectObject(memory, before);
        BITMAPINFO format{};
        format.bmiHeader = {sizeof(BITMAPINFOHEADER), area.width(), -area.height(), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        GetDIBits(memory, bitmap, 0, static_cast<UINT>(area.height()), plain.pixels().data(), &format, DIB_RGB_COLORS);
        DeleteObject(bitmap);
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        say("      %s screen\n", each.isMain ? "main" : "second");
        say("        BitBlt: %s\n", isCutFrom(plain, area) ? "no pointer" : "the pointer is in it");
        // Windows' own tool, which has the keys now.
        const DWORD copies = GetClipboardSequenceNumber();
        tapWith({VK_LWIN, VK_LSHIFT}, 'S');
        sleepFor(3000);
        drag({area.left, area.top}, {area.right, area.bottom}, 800);
        (void)waitUntil([&] { return GetClipboardSequenceNumber() != copies; }, 5000);
        sleepFor(1000);
        const auto theirs = pictureOnTheClipboard();
        say("        Windows' own tool: %u x %u\n", theirs ? theirs->width() : 0, theirs ? theirs->height() : 0);
        if (theirs) {
            say("        %s\n", isCutFrom(*theirs, area) ? "no pointer" : "it isn't like the paper");
            (void)snip::files::writeNew((journey.results / (each.isMain ? L"Windows' own, main.png" : L"Windows' own, second.png")).wstring(), snip::files::toPng(*theirs));
        }
        tap(VK_ESCAPE);
        sleepFor(1000);
    }
    journey.start();
    (void)waitUntil([] { return Link::find(Role::App) != nullptr; }, 20000);
    sleepFor(1000);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    placeTheOther();
    return play(argc, argv,
                {{"The screens", looks},
                 {"On the second screen", onTheSecond},
                 {"Across both", acrossBoth},
                 {"With the pointer on the second screen", [](const Journey& journey) { theView(journey, true); }},
                 {"With the pointer on the main screen", [](const Journey& journey) { theView(journey, false); }},
                 {"A pin", aPin},
                 {"The pointer, for others", howOthersDoIt}},
                5);
}
