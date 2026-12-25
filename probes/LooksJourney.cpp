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

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <future>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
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
    say("        scaling: from %d to %d around what Windows recommends, wanted %d\n", known.least, known.most, wanted.now);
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
void turnTheWheel(Point at, int clicks) {
    glideTo(at);
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_WHEEL;
    input.mi.mouseData = static_cast<DWORD>((clicks < 0 ? -1 : 1) * WHEEL_DELTA);
    for (int i = 0; i < std::abs(clicks); ++i) {
        SendInput(1, &input, sizeof input);
        sleepFor(25);
    }
    sleepFor(500);
}
void scrollDown(HWND window, int times = 1) {
    const Rect place = placeOf(window);
    turnTheWheel({place.right - 60, (place.top + place.bottom) / 2}, -2 * times);
}
// Scrolls if it is further down on the page.
void clickOn(const Journey& journey, HWND window, CONTROLTYPEID kind, const wchar_t* name) {
    auto part = journey.reader.find(window, kind, name, false, 3000);
    for (int i = 0; i < 8 && kind != UIA_ListItemControlTypeId && (!part || part->place.bottom > placeOf(window).bottom - 24); ++i) {
        scrollDown(window);
        part = journey.reader.find(window, kind, name, false, 300);
    }
    if (!part) {
        for (const auto& each : journey.reader.all(window, kind)) {
            say("        there is \"%ls\"\n", each.name.c_str());
        }
        say("        but no \"%ls\"\n", name);
        throw Missing("something is missing in the settings");
    }
    clickAt(middleOf(part->place));
    sleepFor(700);
}

void changesTheSettings(const Journey& journey) {
    const snip::SettingsStore store(L"Software\\Snipping");
    const WithoutPaper withoutPaper;
    HWND const window = openSettings(journey);
    const Rect all{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    const auto tell = [&](const char* when) {
        wchar_t kind[128]{};
        wchar_t title[128]{};
        HWND const front = GetForegroundWindow();
        GetClassNameW(front, kind, 128);
        GetWindowTextW(front, title, 128);
        const auto part = journey.reader.find(window, UIA_ListItemControlTypeId, L"Crosshair panel");
        const Point at = part ? middleOf(part->place) : Point{};
        HWND const there = GetAncestor(WindowFromPoint({at.x, at.y}), GA_ROOT);
        wchar_t kindThere[128]{};
        GetClassNameW(there, kindThere, 128);
        say("        %s: in front is %ls \"%ls\", at %d, %d is %ls, which %s ours, and the pointer is at %d, %d\n", when, kind, title, at.x, at.y, kindThere,
            there == window ? "is" : "isn't", pointerNow().x, pointerNow().y);
    };
    tell("before");
    keep(journey, L"first before", all);
    clickOn(journey, window, UIA_ListItemControlTypeId, L"Crosshair panel");
    tell("after");
    sleepFor(500);
    keep(journey, L"first after", all);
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
    bool hasMore = false;  // also showMore()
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

void openView(const Journey& journey) {
    glideTo({960, 700});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    sleepFor(700);
}
void keepView(const Journey& journey, const std::wstring& name) {
    keep(journey, L"view " + name, {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)});
}
Rect keepCard(const Journey& journey, const std::wstring& name) {
    const Rect place = placeOf(journey.window(L"SnippingPreview", "the preview doesn't come"));
    keep(journey, L"card " + name, {place.left - 30, place.top - 30, place.right + 30, place.bottom + 30});
    return place;
}
// Draws an area in the open view, and says where the card of that snip is.
Rect takeAndKeep(const Journey& journey, const std::wstring& name) {
    glideTo({500, 420});
    press();
    glideTo({980, 760});
    sleepFor(500);
    keep(journey, L"area " + name, {400, 320, 1300, 1000});
    letGo();
    (void)journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(1000);
    return keepCard(journey, name);
}
void clickRight(Point at) {
    glideTo(at);
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sendMouse(MOUSEEVENTF_RIGHTUP);
}

// A menu that is open, by one of its lines. Our own windows stay above all others, but not above that.
void expectInFront(const Journey& journey, const wchar_t* line) {
    const Rect place = lineIn(journey, line).place;
    sleepFor(500);
    for (const int x : {place.left + 4, (place.left + place.right) / 2, place.right - 4}) {
        wchar_t kind[64]{};
        GetClassNameW(WindowFromPoint({x, (place.top + place.bottom) / 2}), kind, 64);
        if (std::wstring_view(kind) != L"#32768") {
            say("        %ls lies over \"%ls\"\n", kind, line);
            expect(false, "nothing lies over the menu");
            return;
        }
    }
    expect(true, "nothing lies over the menu");
}

// With Esc, but not once more than it takes: the next one is for the view.
void closeMenu() {
    const auto isOpen = [] {
        for (HWND menu = nullptr; (menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr;) {
            if (IsWindowVisible(menu)) {
                return true;
            }
        }
        return false;
    };
    for (int i = 0; i < 3 && isOpen(); ++i) {
        tap(VK_ESCAPE);
        sleepFor(400);
    }
}

// Something of each kind, and takes it back.
void drawAndKeep(const Journey& journey, HWND window, const std::wstring& name) {
    const auto sheet = journey.reader.find(window, UIA_ImageControlTypeId, L"Snip");
    if (!sheet) {
        throw Missing("the snip isn't in the window for drawing");
    }
    const auto on = [&](int x, int y) {  // in hundredths of the snip
        return Point{sheet->place.left + x * sheet->place.width() / 100, sheet->place.top + y * sheet->place.height() / 100};
    };
    const auto choose = [&](const wchar_t* tool) {
        const auto button = journey.reader.find(window, UIA_CustomControlTypeId, tool, false);
        if (!button) {
            throw Missing("a tool for drawing is missing");
        }
        clickAt(middleOf(button->place));
        sleepFor(400);
    };
    drag(on(6, 90), on(40, 70));  // with the pen, which is chosen from the start
    choose(L"Arrow");
    drag(on(6, 12), on(36, 24));
    choose(L"Box");
    drag(on(46, 8), on(90, 40));
    choose(L"Text");
    clickAt(on(8, 42));
    sleepFor(500);
    write(L"Look here");
    tap(VK_ESCAPE);
    choose(L"Blur");
    drag(on(56, 56), on(94, 90));
    sleepFor(700);
    keep(journey, L"drawn " + name, placeOf(window));
    // Ours begin with red and nobody chooses another color here, whatever Windows looks like meanwhile.
    const Image screen = pictureOfTheScreen();
    int red = 0;
    for (int y = sheet->place.top; y < sheet->place.top + sheet->place.height() / 2; ++y) {
        for (int x = sheet->place.left; x < sheet->place.right; ++x) {
            const std::uint32_t color = pixelOf(screen, x, y);
            red += (color >> 16) > 0xC0 && (color >> 8 & 0xFF) < 0x50 && (color & 0xFF) < 0x50 ? 1 : 0;
        }
    }
    say("        %d red pixels\n", red);
    expect(red > 500, "the arrow and the box are red, as they are at first");
    for (int i = 0; i < 6; ++i) {
        tapWith({VK_LCONTROL}, 'Z');
        sleepFor(150);
    }
    // Colors and sizes. A second click on a tool opens them.
    const Rect place = placeOf(window);
    for (const wchar_t* const tool : {L"Ballpoint pen", L"Highlight", L"Arrow", L"Box", L"Text"}) {
        choose(tool);
        choose(tool);
        sleepFor(400);
        keep(journey, std::wstring(L"menu ") + tool + L" " + name, {place.left - 10, place.top - 10, place.right + 10, place.bottom + 230});
        clickAt({place.left + 60, place.bottom - 50});  // beside the snip
        sleepFor(400);
    }
    choose(L"Ballpoint pen");  // the next window begins with the last one
}

// Windows says no as long as anyone has a file in there open.
void moveFolder(const fs::path& from, const fs::path& to) {
    std::error_code error;
    if (!waitUntil([&] { fs::rename(from, to, error); return !error; })) {
        throw Missing("the folder can't be moved");
    }
}

// The example on a page stays in place, and the switches below it scroll, wherever on the page the wheel is.
void scrollsOverTheExample(const Journey& journey) {
    const WithoutPaper withoutPaper;
    HWND const window = openSettings(journey);
    for (const wchar_t* const page : {L"Crosshair panel", L"Preview"}) {
        clickOn(journey, window, UIA_ListItemControlTypeId, page);
        // The list at the left has the same words, and smaller.
        const auto texts = journey.reader.all(window, UIA_TextControlTypeId, page);
        const auto title = std::max_element(texts.begin(), texts.end(), [](const auto& one, const auto& other) { return one.place.height() < other.place.height(); });
        auto switches = journey.reader.all(window, UIA_ButtonControlTypeId);
        std::erase_if(switches, [&](const auto& each) {
            return title == texts.end() || each.place.left < title->place.left - 20 || each.place.top < title->place.bottom || each.place.bottom > placeOf(window).bottom - 20;
        });
        if (switches.empty()) {
            throw Missing("something is missing on that page");
        }
        const auto isHigher = [](const auto& one, const auto& other) { return one.place.top < other.place.top; };
        const auto first = std::min_element(switches.begin(), switches.end(), isHigher);
        const auto part = std::max_element(switches.begin(), switches.end(), isHigher);  // is still in sight after it
        const auto topNow = [&] {
            const auto now = journey.reader.find(window, UIA_ButtonControlTypeId, part->name, true, 1000);
            return now ? now->place.top : -10000;
        };
        const Point onTitle = middleOf(title->place);
        const Point onExample{title->place.left + 60, (title->place.bottom + first->place.top) / 2};
        const Point beside{placeOf(window).right - 60, onExample.y};
        for (const auto& [where, at] : {std::pair{"over the title", onTitle}, std::pair{"over the example", onExample}, std::pair{"beside the example", beside}}) {
            const int before = topNow();
            turnTheWheel(at, -1);
            const int after = topNow();
            turnTheWheel(at, 1);
            const int again = topNow();
            say("        %ls, %s: \"%ls\" goes from %d to %d and back to %d\n", page, where, part->name.c_str(), before, after, again);
            expect(after < before && again == before, "the wheel scrolls the page there too");
        }
    }
    close(window);
}

// The settings as they were, whatever happens in between.
class Unchanged {
public:
    Unchanged() = default;
    ~Unchanged() {
        store.saveFolders(folders, store.loadFolders());
        store.save(settings, store.load());
        sleepFor(1000);
    }
    Unchanged(const Unchanged&) = delete;
    Unchanged& operator=(const Unchanged&) = delete;

    const snip::SettingsStore store{L"Software\\Snipping"};
    const Settings settings = store.load();
    const snip::FolderSettings folders = store.loadFolders();
};

// What the card says while many are taken quickly, and once saving was stopped on it.
void showSeries(const Journey& journey, const std::wstring& name) {
    const Unchanged before;
    const auto takeSome = [&](int count) {
        for (int i = 0; i < count; ++i) {
            journey.take({500 + 20 * i, 420, 900 + 20 * i, 700}, 100);
        }
        sleepFor(1000);
    };
    const auto stopSaving = [&] {
        journey.click(journey.window(L"SnippingPreview", "the preview isn't there"), L"Stop saving");
        glideTo({960, 700});
        sleepFor(500);
    };
    journey.saveInto(journey.saved);
    takeSome(7);
    (void)keepCard(journey, L"many saved " + name);
    stopSaving();
    (void)keepCard(journey, L"stopped " + name);
    takeSome(3);
    (void)keepCard(journey, L"3 more " + name);

    const fs::path away = journey.results / L"Moved away";
    journey.saveInto(journey.saved);
    moveFolder(journey.saved, away);
    takeSome(5);
    (void)keepCard(journey, L"5 not saved " + name);
    moveFolder(away, journey.saved);
    sleepFor(2000);

    Settings windows = before.settings;
    applyLook(windows, snip::Look::LikeWindows);
    before.store.save(windows, before.settings);
    journey.saveInto(journey.saved);
    openView(journey);
    keepView(journey, L"like Windows, folder " + name);
    (void)takeAndKeep(journey, L"like Windows, folder " + name);
    stopSaving();
    (void)keepCard(journey, L"like Windows, stopped " + name);
}

// The icon beside the clock, or behind the arrow there, without and with the mark for saving.
void showIcon(const Journey& journey, const std::wstring& name) {
    const Unchanged before;
    const WithoutPaper withoutPaper;  // it lies over the taskbar
    HWND const taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    const auto keepIcon = [&](const std::wstring& what) {
        const auto arrow = journey.reader.find(taskbar, UIA_ButtonControlTypeId, L"Notification Chevron", true, 1500);
        if (!arrow) {
            for (const auto& each : journey.reader.all(taskbar, UIA_ButtonControlTypeId)) {
                say("        on the taskbar there is \"%ls\"\n", each.name.c_str());
            }
        } else {
            clickAt(middleOf(arrow->place));
        }
        sleepFor(1000);
        keep(journey, what + L" " + name, {GetSystemMetrics(SM_CXSCREEN) - 480, GetSystemMetrics(SM_CYSCREEN) - 270, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)});
        if (arrow) {
            tap(VK_ESCAPE);
            sleepFor(500);
        }
    };
    keepIcon(L"icon");
    journey.saveInto(journey.saved);
    keepIcon(L"icon while saving");
}

// Like Windows, every menu but the pin's, a folder that is chosen, and a save that fails.
void showMore(const Journey& journey, const std::wstring& name) {
    const Unchanged before;
    Settings windows = before.settings;
    applyLook(windows, snip::Look::LikeWindows);
    before.store.save(windows, before.settings);
    sleepFor(1000);
    openView(journey);
    keepView(journey, L"like Windows " + name);
    (void)takeAndKeep(journey, L"like Windows " + name);
    before.store.save(before.settings, windows);

    snip::FolderSettings folders = before.folders;
    folders.numbered[0] = journey.saved.wstring();
    folders.numbered[2] = journey.elsewhere.wstring();
    before.store.saveFolders(folders, before.folders);
    sleepFor(1000);

    const auto keepMenu = [&](const wchar_t* line, const std::wstring& what, const Rect& around) {
        expectInFront(journey, line);
        keep(journey, L"menu " + what + L" " + name, around);
    };
    const Rect top{300, 0, 1620, 420};
    openView(journey);
    clickOnTheToolbar(journey, L"Where snips go");
    keepMenu(L"Client work", L"folders", top);
    closeMenu();
    clickOnTheToolbar(journey, L"Delay");
    keepMenu(L"Snip in 3 seconds", L"delay", top);
    closeMenu();
    const auto button = onTheToolbar(journey, L"Full screen snip");
    if (!button) {
        throw Missing("the toolbar isn't there");
    }
    clickRight(middleOf(button->place));
    clickAt(middleOf(lineIn(journey, L"Recent snips").place));
    keepMenu(L"Settings", L"toolbar", top);
    closeMenu();

    tap('1');
    sleepFor(500);
    keepView(journey, L"folder " + name);
    const Rect card = takeAndKeep(journey, L"folder " + name);
    clickRight(middleOf(card));
    keepMenu(L"Copy", L"card", {card.left - 300, card.top - 60, card.right + 30, card.bottom + 30});
    closeMenu();
    // As the icon beside the clock does it, which may be hidden there.
    glideTo({1500, 1060});
    HWND const icon = FindWindowW(L"SnippingTray", nullptr);
    PostMessageW(icon, WM_APP, MAKEWPARAM(1500, 1000), MAKELPARAM(WM_CONTEXTMENU, 1));
    keepMenu(L"Settings", L"icon", {1200, 600, 1920, 1080});
    PostMessageW(icon, WM_CANCELMODE, 0, 0);
    sleepFor(500);

    {
        const WithoutPaper withoutPaper;
        HWND const settings = openSettings(journey);
        clickOn(journey, settings, UIA_ListItemControlTypeId, L"Folders");
        keep(journey, L"settings Folders in use " + name, placeOf(settings));
        close(settings);
    }

    const fs::path away = journey.results / L"Moved away";
    moveFolder(journey.saved, away);
    openView(journey);
    (void)takeAndKeep(journey, L"not saved " + name);
    moveFolder(away, journey.saved);
    sleepFor(2000);
}

void showAll(const Journey& journey, const std::wstring& name, const Expected& expected) {
    showIcon(journey, name);
    // The view, with an area being drawn
    openView(journey);
    const auto button = onTheToolbar(journey, L"Delay");
    if (!button) {
        throw Missing("the toolbar isn't there");
    }
    keepView(journey, name);
    expectShade("the toolbar has the shade of Windows' apps", brightnessAt(pictureOfTheScreen(), {button->place.left + 3, button->place.top + 3}), expected.darkApps);
    const int height = snip::look::toolbar::Button * expected.scaling / 100;
    expect(std::abs(button->place.height() - height) <= 1, "and its buttons have the size of this scaling");
    const Rect place = takeAndKeep(journey, name);
    expect(isIn(place, workArea()), "the preview is on the screen as a whole");
    expectShade("the preview has the shade of Windows itself", brightnessAt(pictureOfTheScreen(), {place.left + 3, place.top + 3}), expected.darkWindows);

    // A pin with its menu
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    clickRight(middleOf(placeOf(pin)));
    expectInFront(journey, L"Copy");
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
        drawAndKeep(journey, drawing, name);
        close(drawing);
    }

    // The settings, each page
    HWND const settings = openSettings(journey);
    expect(placeOf(settings).height() <= workArea().height() + 16, "the settings fit on the screen");
    for (const wchar_t* const page : {L"General", L"Folders", L"Crosshair panel", L"Preview", L"Pins", L"GIF", L"Shortcuts", L"About"}) {
        clickOn(journey, settings, UIA_ListItemControlTypeId, page);
        keep(journey, std::wstring(L"settings ") + page + L" " + name, placeOf(settings));
        if (const std::wstring_view which = page; which == L"General" || which == L"Crosshair panel" || which == L"Preview") {
            scrollDown(settings, 15);
            keep(journey, std::wstring(L"settings ") + page + L", the end " + name, placeOf(settings));
        }
    }
    close(settings);
}

// Changes how Windows looks, and brings it back whatever happens.
void inLook(const std::function<void()>& change, const std::function<void()>& back, const std::function<void()>& show) {
    try {
        change();
        sleepFor(4000);
        show();
    } catch (...) {
        tap(VK_ESCAPE, 2);
        back();
        sleepFor(4000);
        throw;
    }
    back();
    sleepFor(4000);
}
void inLook(const Journey& journey, const std::wstring& name, const Expected& expected, const std::function<void()>& change,
            const std::function<void()>& back) {
    inLook(change, back, [&] {
        if (HWND const left = seenSettings()) {  // from a step that failed
            close(left);
        }
        showAll(journey, name, expected);
        if (expected.hasMore) {
            showMore(journey, name);
            showSeries(journey, name);
        }
    });
}

// Why a key does nothing, in a line below the toolbar. R only says so before the first snip of all.
void showLines(const Journey& journey, const std::wstring& name) {
    for (const auto& [key, what] : {std::pair{'R', L"last area"}, std::pair{'E', L"File Explorer"}, std::pair{'9', L"number"}}) {
        openView(journey);
        const Rect top{560, 0, 1360, 240};
        const Image before = pictureOfTheScreen();
        tap(static_cast<WORD>(key));
        sleepFor(500);
        const Image after = pictureOfTheScreen();
        int changed = 0;
        for (int y = snip::look::toolbar::Button; y < top.bottom; ++y) {
            for (int x = top.left; x < top.right; ++x) {
                changed += pixelOf(before, x, y) != pixelOf(after, x, y) ? 1 : 0;
            }
        }
        say("        %c: %d pixels below the toolbar are others\n", key, changed);
        expect(changed > 2000, "a line below the toolbar says why the key does nothing");
        keep(journey, std::wstring(L"line ") + what + L" " + name, top);
        tap(VK_ESCAPE);
        sleepFor(500);
    }
}

// Windows has another list of colors in high contrast, and chooses the first of them by itself once the menu
// of a tool opens. What a person has chosen stays all the same, and so does what they choose there.
void keepsTheColor(const Journey& journey) {
    enum class Does { Nothing, OpensTheMenu, PassesWithKeys, ChoosesGreen };
    // Draws an arrow in a new window for drawing, and says which color it has.
    const auto arrowAfter = [&](Does what, const std::wstring& name) {
        journey.take({300, 300, 900, 700});
        const auto draw = journey.reader.find(journey.window(L"SnippingPreview", "the preview doesn't come"), UIA_ButtonControlTypeId, L"Draw");
        if (!draw) {
            throw Missing("the button for drawing is missing");
        }
        clickAt(middleOf(draw->place));
        const WithoutPaper withoutPaper;
        HWND const window = journey.window(L"SnippingControls", "the window for drawing doesn't come", 20000);
        sleepFor(2500);
        const auto sheet = journey.reader.find(window, UIA_ImageControlTypeId, L"Snip");
        const auto arrow = journey.reader.find(window, UIA_CustomControlTypeId, L"Arrow", false);
        const auto pen = journey.reader.find(window, UIA_CustomControlTypeId, L"Ballpoint pen", false);
        if (!sheet || !arrow || !pen) {
            throw Missing("the window for drawing isn't complete");
        }
        const Rect place = placeOf(window);
        const Point button = middleOf(arrow->place);
        clickAt(button);
        sleepFor(400);
        std::uint32_t green = 0;
        if (what != Does::Nothing) {
            clickAt(button);  // opens its menu
            sleepFor(800);
            if (what == Does::PassesWithKeys) {
                tap(VK_TAB);
                tapWith({VK_LSHIFT}, VK_TAB);
                tapWith({VK_LSHIFT}, VK_TAB);
                sleepFor(300);
            } else if (what == Does::ChoosesGreen) {
                const Point at{button.x - 80, button.y + 192};  // in the third row
                green = pixelOf(pictureOfTheScreen(), at.x, at.y);
                clickAt(at);
                sleepFor(500);
            }
            keep(journey, L"color menu " + name, {place.left - 10, place.top - 10, place.right + 10, place.bottom + 230});
            clickAt({place.left + 60, place.bottom - 50});  // beside the snip
            sleepFor(500);
        }
        const int line = (sheet->place.top + sheet->place.bottom) / 2;
        drag({sheet->place.left + 40, line}, {sheet->place.right - 40, line});
        glideTo({place.left + 60, place.bottom - 50});
        sleepFor(700);
        keep(journey, L"color " + name, place);
        const std::uint32_t color = pixelOf(pictureOfTheScreen(), (sheet->place.left + sheet->place.right) / 2, line);
        say("        %ls: the arrow is %06X", name.c_str(), color);
        say(what == Does::ChoosesGreen ? ", and %06X was chosen\n" : "\n", green);
        tapWith({VK_LCONTROL}, 'Z');
        sleepFor(300);
        clickAt(middleOf(pen->place));  // the next window begins with the last one
        close(window);
        return std::pair(color, green);
    };
    const auto isRed = [](std::uint32_t color) { return (color >> 16) > 0xC0 && (color >> 8 & 0xFF) < 0x50 && (color & 0xFF) < 0x50; };
    const auto inHighContrast = [](const std::function<void()>& what) {
        inLook([] { setHighContrast(true); }, [] { setHighContrast(false); }, what);
    };
    expect(isRed(arrowAfter(Does::Nothing, L"at first").first), "at first the arrow is red");
    inHighContrast([&] { expect(isRed(arrowAfter(Does::OpensTheMenu, L"in high contrast").first), "also in high contrast, after its menu was open"); });
    expect(isRed(arrowAfter(Does::Nothing, L"after high contrast").first), "and after that");
    inHighContrast([&] { expect(isRed(arrowAfter(Does::PassesWithKeys, L"with the keyboard").first), "also after the keyboard went through the colors"); });
    expect(isRed(arrowAfter(Does::Nothing, L"after the keyboard").first), "and after that");
    std::uint32_t green = 0;
    inHighContrast([&] {
        const auto [color, chosen] = arrowAfter(Does::ChoosesGreen, L"green");
        green = chosen;
        expect(!isRed(chosen) && color == chosen, "a color that is chosen in high contrast is the one it draws with");
    });
    expect(arrowAfter(Does::Nothing, L"after green").first == green, "and that one stays");
    expect(arrowAfter(Does::OpensTheMenu, L"after green, with the menu").first == green, "also after the usual menu was open");
}

// ---- What Windows' own tool draws around an area, beside ours

constexpr std::array<std::uint32_t, 5> Tiles{0xFFFFFF, 0x000000, 0x808080, 0x0078D7, 0xE81123};
constexpr int TileWidth = 160;
constexpr int TileHeight = 100;
std::uint32_t tileAt(int x, int y) { return Tiles[static_cast<std::size_t>(x / TileWidth + 2 * (y / TileHeight)) % Tiles.size()]; }

class Floor {
public:
    Floor() {
        std::promise<void> ready;
        thread_ = std::thread([this, &ready] {
            WNDCLASSW description{};
            description.lpfnWndProc = [](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
                if (message == WM_PAINT) {
                    PAINTSTRUCT about{};
                    HDC const device = BeginPaint(window, &about);
                    for (int y = 0; y < 1080; y += TileHeight) {
                        for (int x = 0; x < 1920; x += TileWidth) {
                            const RECT tile{x, y, x + TileWidth, y + TileHeight};
                            const std::uint32_t color = tileAt(x, y);
                            SetDCBrushColor(device, RGB(color >> 16 & 0xFF, color >> 8 & 0xFF, color & 0xFF));
                            FillRect(device, &tile, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                        }
                    }
                    EndPaint(window, &about);
                    return 0;
                }
                return DefWindowProcW(window, message, wide, data);
            };
            description.hInstance = GetModuleHandleW(nullptr);
            description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            description.lpszClassName = L"ProbeFloor";
            RegisterClassW(&description);
            HWND const window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, description.lpszClassName, L"Floor", WS_POPUP, 0, 0, 1920, 1080, nullptr, nullptr,
                                                description.hInstance, nullptr);
            ShowWindow(window, SW_SHOW);
            SetForegroundWindow(window);
            UpdateWindow(window);
            ready.set_value();
            MSG message;
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                DispatchMessageW(&message);
            }
            DestroyWindow(window);
        });
        ready.get_future().wait();
        sleepFor(500);
    }
    ~Floor() {
        PostThreadMessageW(GetThreadId(thread_.native_handle()), WM_QUIT, 0, 0);
        thread_.join();
    }
    Floor(const Floor&) = delete;
    Floor& operator=(const Floor&) = delete;

private:
    std::thread thread_;
};

// Without the pointer
Image rawScreen() {
    glideTo(pointerNow(), 10);
    const int width = GetSystemMetrics(SM_CXSCREEN);
    const int height = GetSystemMetrics(SM_CYSCREEN);
    Image image(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    HDC const screen = GetDC(nullptr);
    HDC const memory = CreateCompatibleDC(screen);
    HBITMAP const bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ const before = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, width, height, screen, 0, 0, SRCCOPY | CAPTUREBLT);
    SelectObject(memory, before);
    BITMAPINFO format{};
    format.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    GetDIBits(memory, bitmap, 0, static_cast<UINT>(height), image.pixels().data(), &format, DIB_RGB_COLORS);
    for (std::size_t i = 3; i < image.pixels().size(); i += 4) {
        image.pixels()[i] = std::byte{0xFF};
    }
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return image;
}

void keepLarge(const Journey& journey, const std::wstring& name, const Image& from, const Rect& part, int times) {
    Image large(static_cast<std::uint32_t>(part.width() * times), static_cast<std::uint32_t>(part.height() * times));
    for (std::uint32_t y = 0; y < large.height(); ++y) {
        for (std::uint32_t x = 0; x < large.width(); ++x) {
            const std::uint32_t color = 0xFF000000 | pixelOf(from, part.left + static_cast<int>(x) / times, part.top + static_cast<int>(y) / times);
            std::memcpy(large.row(y).data() + static_cast<std::size_t>(x) * 4, &color, sizeof color);
        }
    }
    (void)snip::files::writeNew((journey.results / (name + L".png")).wstring(), snip::files::toPng(large));
}

bool isWindowsToolThere() {
    HWND const window = FindWindowW(L"Windows.UI.Core.CoreWindow", L"Screen Snipping");
    DWORD cloaked = 1;
    return window && SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked == 0;
}

// Row by row, from 5 pixels outside the line to 7 inside.
void tellCorner(const Image& screen, Point corner) {
    for (int y = -5; y <= 7; ++y) {
        say("          ");
        for (int x = -5; x <= 7; ++x) {
            say(" %02X", pixelOf(screen, corner.x + x, corner.y + y) & 0xFF);
        }
        say("\n");
    }
}

// What the screen shows while the area is held.
Image measureEdge(const Journey& journey, const std::wstring& name, bool isOurs, bool fromBelow = false) {
    const Rect area{400, 250, 1360, 850};  // its upper left corner is on black
    glideTo(fromBelow ? Point{area.right, area.bottom} : Point{area.left, area.top});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    if (!waitUntil([&] { return isOurs ? seenWindow(L"SnippingView") != nullptr : isWindowsToolThere(); })) {
        throw Missing("the tool doesn't come");
    }
    sleepFor(2000);
    const Image dimmed = rawScreen();
    press();
    glideTo(fromBelow ? Point{area.left, area.top} : Point{area.right, area.bottom}, 600);
    sleepFor(1000);
    const Image screen = rawScreen();
    ICONINFO about{};
    if (GetIconInfo(shownPointer(), &about)) {
        BITMAP size{};
        GetObjectW(about.hbmMask, sizeof size, &size);
        say("      %ls: the pointer is %s, %ld x %ld, points at %lu, %lu%s\n", name.c_str(), shownPointer() == LoadCursorW(nullptr, IDC_CROSS) ? "Windows' cross" : "another one", size.bmWidth,
            size.bmHeight, about.xHotspot, about.yHotspot, about.hbmColor ? ", with colors" : "");
        DeleteObject(about.hbmMask);
        DeleteObject(about.hbmColor);
    }
    keepLarge(journey, L"edge left " + name, screen, {area.left - 12, area.top + 30, area.left + 12, area.top + 270}, 4);
    keepLarge(journey, L"edge corner " + name, screen, {area.left - 12, area.top - 12, area.left + 28, area.top + 28}, 12);
    keepLarge(journey, L"edge lower corner " + name, screen, {area.right - 28, area.bottom - 28, area.right + 12, area.bottom + 12}, 12);
    keep(journey, L"edge all " + name, {area.left - 60, area.top - 60, area.right + 60, area.bottom + 60});
    constexpr int Reach = 7;
    const auto tell = [&](const char* side, Point at, Point step) {  // from the outside in
        say("        %-6s on %06X: ", side, tileAt(at.x, at.y));
        for (int i = -Reach; i <= Reach; ++i) {
            say("%s%06X", i == 0 ? " | " : " ", pixelOf(screen, at.x + i * step.x, at.y + i * step.y));
        }
        say("   dimmed %06X\n", pixelOf(dimmed, at.x, at.y));
    };
    say("        the upper left corner on %06X\n", tileAt(area.left, area.top));
    tellCorner(screen, {area.left, area.top});
    for (int y = area.top + 25; y < area.bottom; y += TileHeight) {
        tell("left", {area.left, y}, {1, 0});
    }
    for (int x = area.left + 40; x < area.right - 40; x += TileWidth) {
        tell("top", {x, area.top}, {0, 1});
    }
    for (int y = area.top + 25; y < area.bottom - 60; y += TileHeight) {
        tell("right", {area.right - 1, y}, {-1, 0});
    }
    for (int x = area.left + 40; x < area.right - 60; x += TileWidth) {
        tell("bottom", {x, area.bottom - 1}, {0, -1});
    }
    tap(VK_ESCAPE);
    letGo();
    sleepFor(1000);
    if (isOurs ? seenWindow(L"SnippingView") != nullptr : isWindowsToolThere()) {
        tap(VK_ESCAPE);
        sleepFor(1500);
    }
    (void)waitUntil([] { return !isWindowsToolThere() && seenWindow(L"SnippingView") == nullptr; }, 10000);
    return screen;
}

// A window instead of an area. The button of Windows' own has another name in each version.
constexpr Rect MeasuredWindow{560, 350, 1360, 850};
std::optional<Image> measureWindow(const Journey& journey, const std::wstring& name, bool isOurs) {
    std::optional<Image> seen;
    const Rect area = MeasuredWindow;
    const Paper sheet(area);
    glideTo({300, 900});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    if (!waitUntil([&] { return isOurs ? seenWindow(L"SnippingView") != nullptr : isWindowsToolThere(); })) {
        throw Missing("the tool doesn't come");
    }
    sleepFor(2000);
    std::optional<Reader::Part> button;
    std::optional<Reader::Part> first;
    if (isOurs) {
        button = onTheToolbar(journey, L"Window snip");
        first = onTheToolbar(journey, L"Rectangular snip");
    } else {
        for (const auto kind : {UIA_ButtonControlTypeId, UIA_RadioButtonControlTypeId, UIA_ListItemControlTypeId, UIA_CheckBoxControlTypeId}) {
            for (const auto& part : journey.reader.all(FindWindowW(L"Windows.UI.Core.CoreWindow", L"Screen Snipping"), kind)) {
                say("        Windows' own has \"%ls\" at %d, %d\n", part.name.c_str(), part.place.left, part.place.top);
                if (part.name.starts_with(L"Window")) {
                    button = part;
                } else if (part.name.starts_with(L"Rect")) {
                    first = part;
                }
            }
        }
    }
    if (button) {
        clickAt(middleOf(button->place));
        sleepFor(500);
        glideTo({900, 600});
        sleepFor(1500);
        const Image& screen = seen.emplace(rawScreen());
        const std::wstring what = (isOurs ? L"ours " : L"windows ") + name;
        keep(journey, L"window all " + what, {area.left - 60, area.top - 60, area.right + 60, area.bottom + 60});
        keepLarge(journey, L"window corner " + what, screen, {area.left - 12, area.top - 12, area.left + 28, area.top + 28}, 12);
        keepLarge(journey, L"window lower corner " + what, screen, {area.right - 28, area.bottom - 28, area.right + 12, area.bottom + 12}, 12);
        say("      %ls: the window begins in the middle of each line\n", what.c_str());
        for (const int y : {area.top + 100, area.top + 301}) {
            for (const auto& [side, at, step] : {std::tuple{"left", area.left, 1}, std::tuple{"right", area.right - 1, -1}}) {
                say("        %-6s", side);
                for (int i = -7; i <= 7; ++i) {
                    say("%s%06X", i == 0 ? " | " : " ", pixelOf(screen, at + i * step, y));
                }
                say("   and the window has");
                for (int i = 0; i <= 4; ++i) {
                    say(" %06X", colorAt(at + i * step, y) & 0xFFFFFF);
                }
                say("\n");
            }
        }
    } else {
        expect(false, "there is no button for a window");
    }
    if (first) {
        clickAt(middleOf(first->place));  // it remembers the last one
        sleepFor(300);
    }
    tap(VK_ESCAPE);
    sleepFor(1000);
    if (isOurs ? seenWindow(L"SnippingView") != nullptr : isWindowsToolThere()) {
        tap(VK_ESCAPE);
        sleepFor(1500);
    }
    (void)waitUntil([] { return !isWindowsToolThere(); }, 10000);
    return seen;
}

// Around the area, where the two should look the same.
void compareEdges(const char* what, const Image& windows, const Image& ours, const Rect& area) {
    struct Part {
        const char* name;
        Rect place;
    };
    const Part parts[]{{"all of it", {area.left - 40, area.top - 40, area.right + 40, area.bottom + 40}},
                       {"upper left", {area.left - 40, area.top - 40, area.left + 40, area.top + 40}},
                       {"upper right", {area.right - 40, area.top - 40, area.right + 40, area.top + 40}},
                       {"lower left", {area.left - 40, area.bottom - 40, area.left + 40, area.bottom + 40}},
                       {"lower right", {area.right - 40, area.bottom - 40, area.right + 40, area.bottom + 40}}};
    for (const auto& [name, place] : parts) {
        int others = 0;
        int most = 0;
        int beyond = 0;
        Point worst{};
        for (int y = place.top; y < place.bottom; ++y) {
            for (int x = place.left; x < place.right; ++x) {
                const std::uint32_t one = pixelOf(windows, x, y);
                const std::uint32_t other = pixelOf(ours, x, y);
                int away = 0;
                for (const int shift : {0, 8, 16}) {
                    away = std::max(away, std::abs(static_cast<int>(one >> shift & 0xFF) - static_cast<int>(other >> shift & 0xFF)));
                }
                others += away > 0 ? 1 : 0;
                beyond += away > 9 ? 1 : 0;
                if (away > most) {
                    most = away;
                    worst = {x, y};
                }
            }
        }
        say("      %s, %-11s: %6d pixels are others, by %3d of 255 at most (at %d, %d from the corner of the area or window), %5d by more than 9\n", what, name, others, most, worst.x - area.left,
            worst.y - area.top, beyond);
    }
}

void setAccent(std::uint32_t color) {
    const std::uint32_t blueFirst = 0xFF000000 | (color & 0xFF) << 16 | (color & 0xFF00) | (color >> 16 & 0xFF);
    std::array<std::uint32_t, 8> palette{};
    palette.fill(blueFirst);
    constexpr wchar_t Accent[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent";
    RegSetKeyValueW(HKEY_CURRENT_USER, Accent, L"AccentPalette", REG_BINARY, palette.data(), sizeof palette);
    snip::writeNumber(HKEY_CURRENT_USER, Accent, L"AccentColorMenu", blueFirst);
    snip::writeNumber(HKEY_CURRENT_USER, Accent, L"StartColorMenu", blueFirst);
    snip::writeNumber(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", blueFirst);
    snip::writeNumber(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"ColorizationColor", 0xC4000000 | color);
    snip::writeNumber(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"ColorizationAfterglow", 0xC4000000 | color);
    tellEveryone(L"ImmersiveColorSet");
}

// The second screen, and no other.
void useOnlyTheLargeScreen() {
    DISPLAY_DEVICEW device{};
    device.cb = sizeof device;
    std::wstring first;
    std::wstring second;
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i) {
        if ((device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0) {
            ((device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0 ? first : second) = device.DeviceName;
        }
    }
    if (second.empty()) {
        throw Missing("there is no second screen");
    }
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    mode.dmPelsWidth = 3840;
    mode.dmPelsHeight = 2160;
    const LONG large = ChangeDisplaySettingsExW(second.c_str(), &mode, nullptr, CDS_SET_PRIMARY | CDS_UPDATEREGISTRY | CDS_NORESET, nullptr);
    mode.dmPelsWidth = 0;
    mode.dmPelsHeight = 0;
    const LONG none = ChangeDisplaySettingsExW(first.c_str(), &mode, nullptr, CDS_UPDATEREGISTRY | CDS_NORESET, nullptr);
    const LONG applied = ChangeDisplaySettingsExW(nullptr, nullptr, nullptr, 0, nullptr);
    sleepFor(6000);
    say("        %ls alone: %ld, %ld, %ld, and now it is %d x %d\n", second.c_str(), large, none, applied, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
}

void measureEdges(const Journey& journey) {
    const bool isLarge = environment(L"SNIP_STEPS") == L"large";
    if (isLarge) {
        useOnlyTheLargeScreen();
    }
    const WithoutPaper withoutPaper;
    const Floor floor;
    const snip::SettingsStore store(L"Software\\Snipping");
    Settings ours = store.load();
    const Settings first = ours;
    applyLook(ours, snip::Look::LikeWindows);
    Settings windows = ours;
    windows.takeKeys.isOn = false;
    store.save(ours, first);
    const auto both = [&](const std::wstring& name) {
        std::optional<Image> screens[2];
        std::optional<Image> fromBelow[2];
        std::optional<Image> windowsSeen[2];
        for (const bool isOurs : {false, true}) {
            isOurs ? store.save(ours, windows) : store.save(windows, ours);
            sleepFor(1000);
            try {
                const std::wstring what = (isOurs ? L"ours " : L"windows ") + name;
                screens[isOurs ? 1 : 0].emplace(measureEdge(journey, what, isOurs));
                fromBelow[isOurs ? 1 : 0].emplace(measureEdge(journey, what + L" from below", isOurs, true));
                windowsSeen[isOurs ? 1 : 0] = measureWindow(journey, name, isOurs);
            } catch (const std::exception& error) {
                expect(false, error.what());
                tap(VK_ESCAPE, 2);
                letGo();
                sleepFor(1000);
            }
        }
        if (screens[0] && screens[1]) {
            compareEdges("an area", *screens[0], *screens[1], {400, 250, 1360, 850});
        }
        if (fromBelow[0] && fromBelow[1]) {
            compareEdges("an area from below", *fromBelow[0], *fromBelow[1], {400, 250, 1360, 850});
        }
        if (windowsSeen[0] && windowsSeen[1]) {
            compareEdges("a window", *windowsSeen[0], *windowsSeen[1], MeasuredWindow);
        }
        store.save(ours, windows);
    };
    const auto step = [&](const std::wstring& name, const std::function<void()>& change, const std::function<void()>& back) {
        try {
            change();
            sleepFor(4000);
            both(name);
        } catch (const std::exception& error) {
            expect(false, error.what());
        }
        back();
        sleepFor(4000);
    };
    const auto asNew = [] { setDark(false, true); };
    if (isLarge) {
        for (const int percent : {175, 200, 225, 250, 300, 350}) {
            step(L"light " + std::to_wstring(percent), [=] { setScaling(percent); }, [] { setScaling(100); });
        }
        return;
    }
    step(L"light 100", asNew, asNew);
    for (const int percent : {125, 150, 175, 200, 250, 300}) {
        step(L"light " + std::to_wstring(percent), [=] { setScaling(percent); }, [] { setScaling(100); });
    }
    step(L"high contrast 100", [] { setHighContrast(true); }, [] { setHighContrast(false); });
    step(L"dark, other accent 100", [] { setDark(true, true); setAccent(0xCA5010); }, [&] { asNew(); setAccent(0x0078D7); });
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const auto asNew = [] { setDark(false, true); };  // light apps on a dark Windows, as Windows 10 comes
    if (environment(L"SNIP_STEPS") == L"edges" || environment(L"SNIP_STEPS") == L"large") {
        return play(argc, argv, {{"Windows' own edge", measureEdges}}, 0);
    }
    if (environment(L"SNIP_STEPS") == L"first") {
        return play(argc, argv, {{"The settings with the mouse", changesTheSettings}}, 0);
    }
    if (environment(L"SNIP_STEPS") == L"colors") {
        return play(argc, argv, {{"The color of a tool", keepsTheColor}, {"The wheel over the example in the settings", scrollsOverTheExample}}, 0);
    }
    return play(argc, argv,
                {{"The settings with the mouse", changesTheSettings},
                 {"The wheel over the example in the settings", scrollsOverTheExample},
                 {"The lines below the toolbar", [=](const Journey& journey) {
                      showLines(journey, L"light");
                      inLook([] { setDark(true, true); }, asNew, [&] { showLines(journey, L"dark"); });
                      inLook([] { setHighContrast(true); }, [] { setHighContrast(false); }, [&] { showLines(journey, L"high contrast"); });
                  }},
                 {"Light", [=](const Journey& journey) { inLook(journey, L"light", {.darkApps = false, .darkWindows = true, .hasMore = true}, asNew, asNew); }},
                 {"All light", [=](const Journey& journey) {
                      inLook(journey, L"all light", {.darkApps = false, .darkWindows = false}, [] { setDark(false, false); }, asNew);
                  }},
                 {"Dark", [=](const Journey& journey) {
                      inLook(journey, L"dark", {.darkApps = true, .darkWindows = true, .hasMore = true}, [] { setDark(true, true); }, asNew);
                  }},
                 {"High contrast", [](const Journey& journey) {
                      inLook(journey, L"high contrast", {.hasMore = true}, [] { setHighContrast(true); }, [] { setHighContrast(false); });
                  }},
                 {"Larger text", [](const Journey& journey) {
                      inLook(journey, L"larger text", {.darkApps = false, .darkWindows = true}, [] { setTextPercent(150); }, [] { setTextPercent(100); });
                  }},
                 {"The largest text", [](const Journey& journey) {
                      inLook(journey, L"largest text", {.darkApps = false, .darkWindows = true}, [] { setTextPercent(225); }, [] { setTextPercent(100); });
                  }},
                 {"A screen at 150%", [](const Journey& journey) {
                      inLook(journey, L"150", {.darkApps = false, .darkWindows = true, .scaling = 150}, [] { setScaling(150); }, [] { setScaling(100); });
                  }},
                 {"The color of a tool", keepsTheColor}},
                0);
}
