// The settings with a real mouse, and then all of our windows in every look that Windows can have: light,
// dark, high contrast, larger text, and a screen at 150%. It keeps pictures of them to judge by eye, and
// checks what can be measured. The program is running all the while, so it also has to follow Windows.
//
//   LooksJourney <folder> <SnippingInPictures.exe>
//
// That is the program with its windows in pictures of the screen, see InPictures.cpp.
//
// It presses keys, moves the mouse and changes how Windows looks, so it runs only in Windows Sandbox or on
// a machine of GitHub's that is thrown away afterwards. Anywhere else it refuses to start.
//
// What it leaves in the folder stands in Journey.h.

#include "Journey.h"

#include "core/Settings.h"
#include "settings/SettingsStore.h"
#include "theme/Look.h"
#include "win/Registry.h"

#include <array>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace probe;
using snip::Settings;

namespace {

constexpr wchar_t Personalize[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr wchar_t Accessibility[] = L"Software\\Microsoft\\Accessibility";

// ---- How Windows looks

void tellEveryone(const wchar_t* what) {
    DWORD_PTR ignored = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(what), SMTO_ABORTIFHUNG, 1000, &ignored);
}
void setDark(bool apps, bool windows) {
    snip::writeNumber(HKEY_CURRENT_USER, Personalize, L"AppsUseLightTheme", apps ? 0 : 1);
    snip::writeNumber(HKEY_CURRENT_USER, Personalize, L"SystemUsesLightTheme", windows ? 0 : 1);
    tellEveryone(L"ImmersiveColorSet");
}
void setTextPercent(std::uint32_t percent) {
    snip::writeNumber(HKEY_CURRENT_USER, Accessibility, L"TextScaleFactor", percent);
    // The settings of Windows also change the fonts of menus and titles.
    static const NONCLIENTMETRICSW before = [] {
        NONCLIENTMETRICSW now{};
        now.cbSize = sizeof now;
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof now, &now, 0);
        return now;
    }();
    NONCLIENTMETRICSW fonts = before;
    for (LOGFONTW* const font : {&fonts.lfCaptionFont, &fonts.lfSmCaptionFont, &fonts.lfMenuFont, &fonts.lfStatusFont, &fonts.lfMessageFont}) {
        font->lfHeight = MulDiv(font->lfHeight, static_cast<int>(percent), 100);
    }
    if (!SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof fonts, &fonts, SPIF_SENDCHANGE)) {
        throw Missing("Windows doesn't change its fonts");
    }
    tellEveryone(L"WindowMetrics");
}
void setHighContrast(bool on) {
    wchar_t scheme[] = L"High Contrast Black";
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof contrast;
    contrast.dwFlags = HCF_AVAILABLE | (on ? HCF_HIGHCONTRASTON : 0);
    contrast.lpszDefaultScheme = scheme;
    if (!SystemParametersInfoW(SPI_SETHIGHCONTRAST, sizeof contrast, &contrast, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE)) {
        throw Missing("Windows doesn't change the contrast");
    }
}
// As the settings of Windows do it. There is no official way, and this is only for a machine that is thrown
// away.
void setScaling(int percent) {
    static constexpr int Steps[] = {100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500};
    struct Known {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        std::int32_t least;
        std::int32_t now;
        std::int32_t most;
    };
    struct Wanted {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        std::int32_t now;
    };
    UINT32 paths = 0;
    UINT32 modes = 0;
    GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes);
    std::vector<DISPLAYCONFIG_PATH_INFO> path(paths);
    std::vector<DISPLAYCONFIG_MODE_INFO> mode(modes);
    if (paths == 0 || QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, path.data(), &modes, mode.data(), nullptr) != ERROR_SUCCESS) {
        throw Missing("Windows doesn't tell about the screen");
    }
    Known known{};
    known.header = {static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-3), sizeof known, path[0].sourceInfo.adapterId, path[0].sourceInfo.id};
    const LONG asked = DisplayConfigGetDeviceInfo(&known.header);
    int step = 0;
    while (Steps[step] != percent) {
        ++step;
    }
    Wanted wanted{};
    wanted.header = {static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-4), sizeof wanted, path[0].sourceInfo.adapterId, path[0].sourceInfo.id};
    wanted.now = step + known.least;  // counted from the one that Windows recommends
    const LONG set = DisplayConfigSetDeviceInfo(&wanted.header);
    if (asked != ERROR_SUCCESS || set != ERROR_SUCCESS) {
        say("        Windows doesn't change the scaling: %ld, %ld\n", asked, set);
        throw Missing("the screen keeps its scaling");
    }
}

// ---- Pictures

void keep(const Journey& journey, const std::wstring& name, const Rect& place) {
    const Image screen = pictureOfTheScreen();
    const Rect part = place.intersected(screen.whole());
    if (part.empty()) {
        return;
    }
    const std::size_t start = static_cast<std::size_t>(part.top) * screen.stride() + static_cast<std::size_t>(part.left) * Image::BytesPerPixel;
    const Image cut = Image::fromRows(static_cast<std::uint32_t>(part.width()), static_cast<std::uint32_t>(part.height()),
                                      screen.pixels().subspan(start), screen.stride());
    (void)snip::files::writeNew((journey.results / (name + L".png")).wstring(), snip::files::toPng(cut));
}
int brightnessAt(const Image& screen, Point at) {
    const std::uint32_t color = pixelOf(screen, at.x, at.y);
    return static_cast<int>(((color >> 16 & 0xFF) * 3 + (color >> 8 & 0xFF) * 6 + (color & 0xFF)) / 10);
}
Rect workArea() {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    return snip::capture::toRect(work);
}
bool isIn(const Rect& place, const Rect& room) { return !place.empty() && place.intersected(room) == place; }

// ---- The settings

bool isSettings(HWND window) {
    std::array<wchar_t, 100> title{};
    GetWindowTextW(window, title.data(), static_cast<int>(title.size()));
    return std::wstring_view(title.data()).ends_with(L" settings");
}
// The window for drawing is of the same kind.
HWND seenSettings() {
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"SnippingControls", nullptr)) != nullptr;) {
        if (IsWindowVisible(window) && isSettings(window)) {
            return window;
        }
    }
    return nullptr;
}
void tellWindows(const Journey& journey) {
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"SnippingControls", nullptr)) != nullptr;) {
        std::array<wchar_t, 100> title{};
        GetWindowTextW(window, title.data(), static_cast<int>(title.size()));
        say("        a window \"%ls\", visible %d, in front %d, with\n", title.data(), IsWindowVisible(window), GetForegroundWindow() == window);
        for (const CONTROLTYPEID kind : {UIA_ListItemControlTypeId, UIA_ButtonControlTypeId, UIA_RadioButtonControlTypeId}) {
            for (const auto& each : journey.reader.all(window, kind)) {
                say("            %d \"%ls\" at %d, %d\n", static_cast<int>(kind), each.name.c_str(), each.place.left, each.place.top);
            }
        }
    }
}
HWND openSettings(const Journey& journey) {
    journey.start(L"");  // it runs already, so this opens them
    if (!waitUntil([] { return seenSettings() != nullptr; }, 20000)) {
        throw Missing("the settings don't open");
    }
    sleepFor(2000);
    return seenSettings();
}
void close(HWND window) {
    PostMessageW(window, WM_CLOSE, 0, 0);
    expect(waitUntil([&] { return !IsWindow(window) || !IsWindowVisible(window); }), "it can be closed");
    sleepFor(500);
}
void turnWheel(HWND window, int notches) {
    const Rect place = placeOf(window);
    glideTo({place.right - 60, (place.top + place.bottom) / 2});
    for (int i = 0; i < std::abs(notches); ++i) {
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_WHEEL;
        input.mi.mouseData = static_cast<DWORD>(notches > 0 ? WHEEL_DELTA : -WHEEL_DELTA);
        SendInput(1, &input, sizeof input);
        sleepFor(60);
    }
    sleepFor(500);
}
// Turns the wheel if it is further down on the page.
void clickOn(const Journey& journey, HWND window, CONTROLTYPEID kind, const wchar_t* name) {
    auto part = journey.reader.find(window, kind, name, false, 3000);
    for (int i = 0; i < 8 && kind != UIA_ListItemControlTypeId && (!part || part->place.bottom > placeOf(window).bottom - 24); ++i) {
        turnWheel(window, -2);
        part = journey.reader.find(window, kind, name, false, 300);
    }
    if (!part) {
        say("        there is no \"%ls\"\n", name);
        tellWindows(journey);
        keep(journey, std::wstring(L"without ") + name + L" " + std::to_wstring(GetTickCount()), {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)});
        throw Missing("something is missing in the settings");
    }
    clickAt(middleOf(part->place));
    sleepFor(700);
}

void changesTheSettings(const Journey& journey) {
    const snip::SettingsStore store(L"Software\\Snipping");
    const WithoutPaper withoutPaper;
    HWND const window = openSettings(journey);
    clickOn(journey, window, UIA_ListItemControlTypeId, L"Crosshair panel");
    const bool before = store.load().guideLines;
    clickOn(journey, window, UIA_ButtonControlTypeId, L"Guide lines");
    expect(store.load().guideLines != before, "a click on a switch changes it at once");
    clickOn(journey, window, UIA_ButtonControlTypeId, L"Reset this page");
    expect(store.load().guideLines == Settings{}.guideLines, "Reset this page brings it back");

    clickOn(journey, window, UIA_ListItemControlTypeId, L"General");
    clickOn(journey, window, UIA_RadioButtonControlTypeId, L"Like Windows");
    expect(lookOf(store.load()) == snip::Look::LikeWindows, "Like Windows is one click");
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    expect(onTheToolbar(journey, L"Freeform snip") && journey.reader.all(seenWindow(L"SnippingView"), UIA_ButtonControlTypeId, L"Delay").empty(),
           "and the toolbar has only Windows' own buttons then");
    keep(journey, L"toolbar like Windows", {400, 0, 1520, 120});
    tap(VK_ESCAPE);
    sleepFor(700);
    clickOn(journey, window, UIA_RadioButtonControlTypeId, L"With extras");
    expect(lookOf(store.load()) == snip::Look::WithExtras, "With extras is one more");
    close(window);
}

// ---- All windows in one look

struct Expected {
    std::optional<bool> darkApps;     // nothing in high contrast
    std::optional<bool> darkWindows;
    int scaling = 100;
};

void expectShade(const char* what, int brightness, const std::optional<bool>& isDark) {
    say("        %s: brightness %d\n", what, brightness);
    if (isDark) {
        expect(*isDark ? brightness < 80 : brightness > 180, what);
    } else {
        const DWORD window = GetSysColor(COLOR_WINDOW);
        const int wanted = (GetRValue(window) * 3 + GetGValue(window) * 6 + GetBValue(window)) / 10;
        expect(std::abs(brightness - wanted) < 12, what);
    }
}

void showAll(const Journey& journey, const std::wstring& name, const Expected& expected) {
    // The view, with an area being drawn
    glideTo({960, 700});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    const auto button = onTheToolbar(journey, L"Delay");
    if (!button) {
        throw Missing("the toolbar isn't there");
    }
    sleepFor(700);
    keep(journey, L"view " + name, {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)});
    expectShade("the toolbar has the shade of Windows' apps", brightnessAt(pictureOfTheScreen(), {button->place.left + 3, button->place.top + 3}), expected.darkApps);
    const int height = snip::look::toolbar::Button * expected.scaling / 100;
    expect(std::abs(button->place.height() - height) <= 1, "and its buttons have the size of this scaling");
    glideTo({500, 420});
    press();
    glideTo({980, 760});
    sleepFor(500);
    keep(journey, L"area " + name, {400, 320, 1300, 1000});
    letGo();

    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(1000);
    const Rect place = placeOf(card);
    keep(journey, L"card " + name, {place.left - 30, place.top - 30, place.right + 30, place.bottom + 30});
    expect(isIn(place, workArea()), "the preview is on the screen as a whole");
    expectShade("the preview has the shade of Windows itself", brightnessAt(pictureOfTheScreen(), {place.left + 3, place.top + 3}), expected.darkWindows);

    // A pin with its menu
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    const Point middle = middleOf(placeOf(pin));
    glideTo(middle);
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    (void)lineIn(journey, L"Copy");
    sleepFor(500);
    keep(journey, L"pin " + name, {400, 320, 1300, 1000});
    tap(VK_ESCAPE);
    sleepFor(300);
    tap(VK_ESCAPE);  // the pin has the keyboard
    if (IsWindow(pin) && IsWindowVisible(pin)) {
        for (int i = 0; i < 2; ++i) {
            sendMouse(MOUSEEVENTF_LEFTDOWN);
            sendMouse(MOUSEEVENTF_LEFTUP);
            sleepFor(60);
        }
    }

    // Drawing
    const WithoutPaper withoutPaper;
    if (const auto draw = journey.reader.find(seenWindow(L"SnippingPreview"), UIA_ButtonControlTypeId, L"Draw", true, 1000)) {
        clickAt(middleOf(draw->place));
        HWND const drawing = journey.window(L"SnippingControls", "the window for drawing doesn't come", 20000);
        sleepFor(2500);
        keep(journey, L"drawing " + name, placeOf(drawing));
        expect(isIn(placeOf(drawing).intersected(workArea()), workArea()) && placeOf(drawing).height() <= workArea().height() + 16,
               "the window for drawing fits on the screen");
        close(drawing);
    }

    // The settings, each page
    HWND const settings = openSettings(journey);
    expect(placeOf(settings).height() <= workArea().height() + 16, "the settings fit on the screen");
    for (const wchar_t* const page : {L"General", L"Folders", L"Crosshair panel", L"Preview", L"Pins", L"GIF", L"Shortcuts", L"About"}) {
        clickOn(journey, settings, UIA_ListItemControlTypeId, page);
        keep(journey, std::wstring(L"settings ") + page + L" " + name, placeOf(settings));
    }
    close(settings);
}

// Changes how Windows looks, and brings it back whatever happens.
void inLook(const Journey& journey, const std::wstring& name, const Expected& expected, const std::function<void()>& change,
            const std::function<void()>& back) {
    try {
        change();
        sleepFor(4000);
        if (HWND const left = seenSettings()) {  // from a step that failed
            close(left);
        }
        showAll(journey, name, expected);
    } catch (...) {
        tap(VK_ESCAPE, 2);
        back();
        sleepFor(4000);
        throw;
    }
    back();
    sleepFor(4000);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const auto asNew = [] { setDark(false, true); };  // light apps on a dark Windows, as Windows 10 comes
    return play(argc, argv,
                {{"The settings with the mouse", changesTheSettings},
                 {"Light", [=](const Journey& journey) { inLook(journey, L"light", {.darkApps = false, .darkWindows = true}, asNew, asNew); }},
                 {"Dark", [=](const Journey& journey) {
                      inLook(journey, L"dark", {.darkApps = true, .darkWindows = true}, [] { setDark(true, true); }, asNew);
                  }},
                 {"High contrast", [](const Journey& journey) {
                      inLook(journey, L"high contrast", {}, [] { setHighContrast(true); }, [] { setHighContrast(false); });
                  }},
                 {"Larger text", [](const Journey& journey) {
                      inLook(journey, L"larger text", {.darkApps = false, .darkWindows = true}, [] { setTextPercent(150); }, [] { setTextPercent(100); });
                  }},
                 {"The largest text", [](const Journey& journey) {
                      inLook(journey, L"largest text", {.darkApps = false, .darkWindows = true}, [] { setTextPercent(225); }, [] { setTextPercent(100); });
                  }},
                 {"A screen at 150%", [](const Journey& journey) {
                      inLook(journey, L"150", {.darkApps = false, .darkWindows = true, .scaling = 150}, [] { setScaling(150); }, [] { setScaling(100); });
                  }}},
                0);
}
