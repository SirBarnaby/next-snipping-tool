// Two screens of different sizes and scalings: snips on each and across both, where the toolbar and the
// preview come up, a recording on the second one, a pin that is dragged from one to the other, and a screen
// that is unplugged under it. With real keys, a real mouse and the real program.
//
//   ScreensJourney <folder> <Snipping.exe>
//
// The second screen has to be there already, to the right or to the left of the first one, in whatever
// size and scaling, upright or upside down too. It presses keys, moves the mouse and turns that screen off
// and on, so it runs only in Windows Sandbox or on a machine of GitHub's that is thrown away afterwards.
// Anywhere else it refuses to start.
//
// What it leaves in the folder stands in Journey.h.

#include "Journey.h"
#include "Programs.h"
#include "RecordedClip.h"
#include "ShownClip.h"

#include "core/Settings.h"
#include "settings/SettingsStore.h"
#include "theme/Look.h"
#include "win/Dpi.h"
#include "win/Handle.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cwchar>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

using namespace probe;

namespace {

struct Screen {
    Rect area;
    Rect work;  // without the taskbar
    unsigned dpi = 96;
    std::wstring name;

    [[nodiscard]] Rect inside(const Rect& place) const { return place.moved(area.left, area.top); }
    [[nodiscard]] Point middle() const { return middleOf(area); }
};

// The main one first.
std::vector<Screen> screensNow() {
    std::vector<Screen> all;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, RECT*, LPARAM data) -> BOOL {
            auto& found = *reinterpret_cast<std::vector<Screen>*>(data);
            MONITORINFOEXW about{};
            about.cbSize = sizeof about;
            GetMonitorInfoW(monitor, &about);
            const Screen screen{.area = snip::capture::toRect(about.rcMonitor),
                                .work = snip::capture::toRect(about.rcWork),
                                .dpi = snip::dpiOf(monitor),
                                .name = about.szDevice};
            found.insert((about.dwFlags & MONITORINFOF_PRIMARY) != 0 ? found.begin() : found.end(), screen);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&all));
    return all;
}
std::vector<Screen> bothScreens() {
    auto all = screensNow();
    if (all.size() < 2) {
        throw Missing("there is no second screen");
    }
    return all;
}

// By how much people have turned it, in degrees.
unsigned turnOf(const Screen& screen) {
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    return EnumDisplaySettingsExW(screen.name.c_str(), ENUM_CURRENT_SETTINGS, &mode, 0) ? mode.dmDisplayOrientation * 90 : 0;
}

void sayWhere(const char* what, const Rect& place) {
    say("        %s: %d, %d to %d, %d\n", what, place.left, place.top, place.right, place.bottom);
}
bool isIn(const Rect& place, const Rect& room) { return !place.empty() && place.intersected(room) == place; }
bool isAbout(int a, int b) { return std::abs(a - b) <= 2; }

void startOn(const Journey& journey, const Screen& screen) {
    glideTo({screen.middle().x, screen.middle().y + 100});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
}

// Takes it, and checks what is saved.
void takeAndCompare(const Journey& journey, const Rect& area, const char* what) {
    const auto before = journey.filesIn(journey.saved).size();
    drag({area.left, area.top}, {area.right, area.bottom});
    const bool isSaved = journey.waitForFiles(before + 1, journey.saved) == before + 1;
    const auto picture = isSaved ? journey.pictureIn(journey.filesIn(journey.saved).back()) : std::nullopt;
    expect(picture && isCutFrom(*picture, area), what);
}

// Lower right on this screen, as large as its scaling says.
void expectCardOn(const Journey& journey, const Screen& screen) {
    HWND const window = journey.window(L"SnippingPreview", "the preview doesn't come");
    // It slides in where Windows moves its windows.
    Rect card = placeOf(window);
    waitUntil([&] {
        const Rect before = card;
        sleepFor(200);
        card = placeOf(window);
        return card == before;
    });
    namespace own = snip::look::preview;
    const int gap = snip::look::scaled(own::FromScreenEdge, screen.dpi);
    sayWhere("the preview", card);
    expect(isIn(card, screen.work) && isAbout(card.right, screen.work.right - gap) && isAbout(card.bottom, screen.work.bottom - gap),
           "the preview is at the lower right of that screen");
    expect(isAbout(card.width(), snip::look::scaled(own::Width, screen.dpi)), "and as large as the scaling there says");
}

void snipsOnEach(const Journey& journey) {
    const auto screens = bothScreens();
    for (const Screen& screen : screens) {
        say("        %ls: %d x %d at %d, %d with %u%%, turned by %u degrees\n", screen.name.c_str(), screen.area.width(), screen.area.height(),
            screen.area.left, screen.area.top, screen.dpi * 100 / 96, turnOf(screen));
    }
    journey.start(std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    sleepFor(1000);
    for (const Screen& screen : screens) {
        startOn(journey, screen);
        const auto button = onTheToolbar(journey, L"Rectangular snip");
        if (expect(button && isIn(button->place, screen.area), "the toolbar is on the screen with the pointer")) {
            sayWhere("its first button", button->place);
            expect(isAbout(button->place.height(), snip::look::scaled(snip::look::toolbar::Button, screen.dpi)),
                   "and as large as the scaling there says");
        }
        takeAndCompare(journey, screen.inside({301, 303, 712, 555}), "the snip has each pixel from its place");
        expectCardOn(journey, screen);
    }
}

void snipsAcross(const Journey& journey) {
    const auto screens = bothScreens();
    const bool isRight = screens[1].area.left >= screens[0].area.right;
    const int border = isRight ? screens[1].area.left : screens[0].area.left;
    // As high as both of them are there
    const int top = std::max(screens[0].area.top, screens[1].area.top) + 260;
    for (const Screen& screen : screens) {
        startOn(journey, screen);
        takeAndCompare(journey, {border - 230, top, border + 310, top + 240}, "a snip across both has each pixel from its place");
    }
    sayWhere("the preview", placeOf(journey.window(L"SnippingPreview", "the preview doesn't come")));

    const auto before = journey.filesIn(journey.saved).size();
    startOn(journey, screens[1]);
    if (const auto button = onTheToolbar(journey, L"Full screen snip")) {
        clickAt(middleOf(button->place));
    }
    const bool isSaved = journey.waitForFiles(before + 1, journey.saved) == before + 1;
    const auto picture = isSaved ? journey.pictureIn(journey.filesIn(journey.saved).back()) : std::nullopt;
    expect(picture && picture->width() == static_cast<unsigned>(screens[1].area.width()) &&
               picture->height() == static_cast<unsigned>(screens[1].area.height()),
           "a full screen snip on the second screen is as large as that screen");
}

void snipsAWindow(const Journey& journey) {
    const Screen second = bothScreens()[1];
    const Rect place = second.inside({330, 270, 1030, 710});
    const Paper sheet(place);  // over the other one, and as each pixel says where it is, this looks the same
    startOn(journey, second);
    const auto button = onTheToolbar(journey, L"Window snip");
    if (!button) {
        throw Missing("the button for a window snip is missing");
    }
    clickAt(middleOf(button->place));
    const auto before = journey.filesIn(journey.saved).size();
    clickAt(middleOf(place));
    const bool isSaved = journey.waitForFiles(before + 1, journey.saved) == before + 1;
    const auto picture = isSaved ? journey.pictureIn(journey.filesIn(journey.saved).back()) : std::nullopt;
    expect(picture && isCutFrom(*picture, place), "a window snip on the second screen is that window, pixel by pixel");
}

// The pointer is in the middle of the area when the keys are pressed. Some screens have none of their own,
// and Windows draws it into the picture there.
void leavesOutThePointer(const Journey& journey) {
    const auto screens = bothScreens();
    const snip::SettingsStore store(L"Software\\Snipping");
    const snip::Settings without = store.load();
    snip::Settings with = without;
    with.pointerInSnips = true;
    const Rect place{700, 500, 1000, 740};
    for (const bool isWanted : {false, true}) {
        if (isWanted) {
            store.save(with, without);
            sleepFor(800);
        }
        for (const Screen& screen : screens) {
            const Rect area = screen.inside(place);
            const Point at = middleOf(area);
            glideTo(at);
            sleepFor(500);
            const auto before = journey.filesIn(journey.saved).size();
            tapWith({VK_LWIN, VK_LSHIFT}, 'S');
            (void)journey.window(L"SnippingView", "the view doesn't come");
            drag({area.left, area.top}, {area.right, area.bottom});
            const bool isSaved = journey.waitForFiles(before + 1, journey.saved) == before + 1;
            const auto picture = isSaved ? journey.pictureIn(journey.filesIn(journey.saved).back()) : std::nullopt;
            int beside = 0;
            int elsewhere = 0;
            for (int y = 0; picture && y < area.height(); ++y) {
                for (int x = 0; x < area.width(); ++x) {
                    const bool isOther = pixelOf(*picture, x, y) != (colorAt(area.left + x, area.top + y) & 0xFFFFFF);
                    const bool isNear = std::abs(area.left + x - at.x) < 50 && std::abs(area.top + y - at.y) < 50;
                    (isNear ? beside : elsewhere) += isOther ? 1 : 0;
                }
            }
            say("        %ls: %d other pixels at the pointer, %d elsewhere\n", screen.name.c_str(), beside, elsewhere);
            if (isWanted) {
                expect(picture && elsewhere == 0 && beside > 40, "turned on, the pointer is in the snip, and only where it was");
            } else {
                expect(picture && elsewhere == 0 && beside == 0, "the pointer isn't in the snip");
            }
            // And C reads what is under it.
            glideTo(at);
            sleepFor(300);
            tapWith({VK_LWIN, VK_LSHIFT}, 'S');
            (void)journey.window(L"SnippingView", "the view doesn't come");
            sleepFor(700);
            const Point here = pointerNow();
            tap('C');
            const bool isClosed = waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 3000);
            sleepFor(300);
            wchar_t wanted[8]{};
            std::swprintf(wanted, std::size(wanted), L"#%06X", colorAt(here.x, here.y) & 0xFFFFFF);
            const std::wstring words = wordsOnClipboard();
            say("        the clipboard has \"%ls\", and there is %ls\n", words.c_str(), wanted);
            if (!expect(isClosed && words == wanted, "C copies the color under the pointer, and not that of the pointer")) {
                tap(VK_ESCAPE);
            }
        }
    }
    store.save(without, with);
    sleepFor(800);
}

// Our cross has the size of Windows' own on each screen, also while an area is dragged from one to the other.
void hasTheCross(const Journey& journey) {
    const auto screens = bothScreens();
    const auto widthOfTheCross = [] {
        ICONINFO about{};
        if (!isOwnCross() || !GetIconInfo(shownPointer(), &about)) {
            return 0L;
        }
        BITMAP size{};
        GetObjectW(about.hbmMask, sizeof size, &size);
        DeleteObject(about.hbmMask);
        DeleteObject(about.hbmColor);
        return size.bmWidth;
    };
    const auto spotOn = [](const Screen& screen) { return Point{screen.middle().x + 90, screen.middle().y + 130}; };
    std::vector<long> hovering;
    startOn(journey, screens[0]);
    for (const Screen& screen : screens) {
        glideTo(spotOn(screen));
        sleepFor(400);
        hovering.push_back(widthOfTheCross());
        say("        %ls, %u%%: the cross is %ld pixels wide\n", screen.name.c_str(), screen.dpi * 100 / 96, hovering.back());
    }
    expect(hovering[0] > 0 && hovering[1] > 0, "the pointer is our own cross on both screens");
    // Windows' own grows only from 150% on.
    const bool isLarger = GetSystemMetricsForDpi(SM_CXCURSOR, screens[1].dpi) > GetSystemMetricsForDpi(SM_CXCURSOR, screens[0].dpi);
    expect((hovering[1] > hovering[0]) == isLarger, "and larger where Windows' own is");
    glideTo(spotOn(screens[0]));
    press();
    for (const std::size_t i : {std::size_t{0}, std::size_t{1}, std::size_t{0}}) {
        glideTo({spotOn(screens[i]).x + 40, spotOn(screens[i]).y + 30}, 500);
        sleepFor(400);
        const long width = widthOfTheCross();
        say("        dragged to %ls: %ld pixels\n", screens[i].name.c_str(), width);
        expect(width == hovering[i], "with the button held it has the size for that screen too");
    }
    tap(VK_ESCAPE);
    letGo();
    if (!waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 3000)) {
        tap(VK_ESCAPE);
    }
    sleepFor(500);
}

// The moving clip, above the paper.
class ClipThere {
public:
    explicit ClipThere(const Point& corner) : process_(startSelf(L"clip " + std::to_wstring(corner.x) + L" " + std::to_wstring(corner.y))) {
        if (!waitUntil([] { return seenWindow(ClipWindow) != nullptr; })) {
            endProgram(process_);
            throw Missing("the moving clip doesn't come");
        }
        sleepFor(1000);
    }
    ~ClipThere() { endProgram(process_); }
    ClipThere(const ClipThere&) = delete;
    ClipThere& operator=(const ClipThere&) = delete;

private:
    snip::Handle process_;
};

std::optional<fs::path> gifIn(const fs::path& folder) {
    std::error_code none;
    for (const auto& each : fs::directory_iterator(folder, none)) {
        if (each.path().extension() == L".gif") {
            return each.path();
        }
    }
    return std::nullopt;
}

void recordsOnTheSecond(const Journey& journey) {
    const Screen second = bothScreens()[1];
    const Rect area = second.inside({300, 260, 300 + ClipWidth, 260 + ClipHeight});
    const Rect strip{area.left, area.top + PhotoHeight, area.right, area.bottom};
    const ClipThere clip({area.left, area.top});
    pictureFolder = journey.results;
    glideTo({area.left, area.top});
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    (void)journey.window(L"SnippingView", "the view for the area doesn't come");
    drag({area.left, area.top}, {area.right, area.bottom});
    const Time began = snip::now();
    const Rect bar = placeOf(journey.window(L"SnipRecordingBar", "the bar doesn't come"));
    sayWhere("the bar", bar);
    expect(isIn(bar, second.area), "the bar is on the screen that is recorded");
    Walk walk(strip);
    sleepFor(4000);
    const auto seen = walk.stop();
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    const Time stopped = snip::now();
    waitUntil([&] { return gifIn(journey.saved).has_value(); }, 20000);
    expectCardOn(journey, second);
    const GifFacts gif = factsOf(needed(gifIn(journey.saved), "no GIF was saved"), area, area);
    checkClip(gif, area, msOf(stopped - began));
    checkPointer(gif, seen);
}

// The recorded area is dragged from the second screen to the first, and the GIF goes on with what is there. A clip
// lies on both, each in the same place of the area.
void takesTheAreaAlong(const Journey& journey) {
    const auto screens = bothScreens();
    const auto areaOn = [](const Screen& screen) { return screen.inside({300, 260, 300 + ClipWidth, 260 + ClipHeight}); };
    const Rect from = areaOn(screens[1]);
    const Rect to = areaOn(screens[0]);
    const ClipThere clip({to.left, to.top});
    std::optional<ClipThere> before(std::in_place, Point{from.left, from.top});
    const auto known = gifIn(journey.saved);
    if (known) {
        fs::remove(*known);
    }
    glideTo({from.left, from.top});
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    (void)journey.window(L"SnippingView", "the view for the area doesn't come");
    drag({from.left, from.top}, {from.right, from.bottom});
    const auto arrows = arrowsIn(journey.reader, journey.window(L"SnipRecordingBar", "the bar doesn't come"));
    const Point hold = middleOf(needed(arrows, "there are no arrows in the bar").place);
    glideTo(hold);
    sleepFor(1000);
    const Time began = snip::now();
    drag(hold, {hold.x + to.left - from.left, hold.y + to.top - from.top}, 1500);
    const Rect there = placeOf(journey.window(L"SnipRecordingBar", "the bar is gone"));
    sayWhere("the bar", there);
    expect(isIn(there, screens[0].area) && std::abs(there.right - to.right) < 10, "the bar has come along to the first screen");
    before.reset();  // so what goes on in the GIF can only come from the first one
    const Time ended = snip::now();
    sleepFor(2500);
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    waitUntil([&] { return gifIn(journey.saved).has_value(); }, 20000);
    expectCardOn(journey, screens[0]);
    const GifFacts gif = factsOf(needed(gifIn(journey.saved), "no GIF was saved"), from, from);
    const auto countIf = [&](auto isWanted) {
        return std::ranges::count_if(gif.frames, [&](const FrameFacts& frame) { return frame.clock && isWanted(*frame.clock); });
    };
    const auto since = [](std::uint32_t clock, Time time) { return static_cast<std::int16_t>(clock - onTheClock(time)); };
    const auto early = countIf([&](std::uint32_t clock) { return since(clock, began) < 0; });
    const auto late = countIf([&](std::uint32_t clock) { return since(clock, ended) > 50; });
    say("        %zu frames, %td from before the move and %td from after it\n", gif.frames.size(), early, late);
    expect(early > 5 && late > 10, "the GIF goes on with what is on the first screen");
}

// Where the picture of a pin lies, without the line around it.
Rect pictureOfPin(HWND pin, const Rect& snipped) {
    const Rect place = placeOf(pin);
    const int edge = (place.width() - snipped.width()) / 2;
    return {place.left + edge, place.top + edge, place.right - edge, place.bottom - edge};
}

// Turns a screen off, as if it was unplugged, and on again.
class Unplugged {
public:
    explicit Unplugged(std::wstring name) : name_(std::move(name)) {
        before_.dmSize = sizeof before_;
        if (!EnumDisplaySettingsExW(name_.c_str(), ENUM_CURRENT_SETTINGS, &before_, 0)) {
            throw Missing("the second screen has no settings");
        }
        DEVMODEW none{};
        none.dmSize = sizeof none;
        none.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
        change(none);
    }
    ~Unplugged() { plugIn(); }
    Unplugged(const Unplugged&) = delete;
    Unplugged& operator=(const Unplugged&) = delete;

    void plugIn() {
        if (std::exchange(isOff_, false)) {
            before_.dmFields |= DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
            change(before_);
        }
    }

private:
    void change(DEVMODEW& mode) const {
        const LONG result = ChangeDisplaySettingsExW(name_.c_str(), &mode, nullptr, CDS_UPDATEREGISTRY | CDS_NORESET, nullptr);
        const LONG applied = ChangeDisplaySettingsExW(nullptr, nullptr, nullptr, 0, nullptr);
        if (result != DISP_CHANGE_SUCCESSFUL || applied != DISP_CHANGE_SUCCESSFUL) {
            say("        Windows doesn't change the screen: %ld, %ld\n", result, applied);
        }
        sleepFor(4000);
    }

    std::wstring name_;
    DEVMODEW before_{};
    bool isOff_ = true;
};

void movesAPin(const Journey& journey) {
    const auto screens = bothScreens();
    const Rect area = screens[1].inside({420, 330, 820, 570});
    startOn(journey, screens[1]);
    takeAndCompare(journey, area, "a snip for the pin");
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    sayWhere("the pin", placeOf(pin));
    expect(pictureOfPin(pin, area) == area, "the pin lies exactly where it was snipped, at its real size");

    // To the first screen and into a snip there
    const Point from = middleOf(area);
    const Point to = middleOf(screens[0].inside({500, 400, 900, 640}));
    drag(from, to, 900);
    sleepFor(500);
    const Rect moved = area.moved(to.x - from.x, to.y - from.y);
    sayWhere("the pin", placeOf(pin));
    expect(pictureOfPin(pin, area) == moved, "dragged to the first screen it keeps its size, and follows the pointer exactly");
    const auto before = journey.filesIn(journey.saved).size();
    const Rect part{moved.left + 40, moved.top + 30, moved.left + 340, moved.top + 200};
    startOn(journey, screens[0]);
    drag({part.left, part.top}, {part.right, part.bottom});
    const bool isSaved = journey.waitForFiles(before + 1, journey.saved) == before + 1;
    const auto picture = isSaved ? journey.pictureIn(journey.filesIn(journey.saved).back()) : std::nullopt;
    expect(picture && isCutFrom(*picture, part.moved(from.x - to.x, from.y - to.y)), "and shows the same there, pixel by pixel");
    drag(to, from, 900);
    sleepFor(500);
    expect(pictureOfPin(pin, area) == area, "and back again");

    {
        Unplugged off(screens[1].name);
        const auto left = screensNow();
        journey.paper.coverAll();
        if (expect(left.size() == 1, "the second screen is off")) {
            sayWhere("the pin", placeOf(pin));
            expect(IsWindowVisible(pin) && isIn(pictureOfPin(pin, area), left[0].area), "the pin comes to the screen that is left, as a whole");
            startOn(journey, left[0]);
            takeAndCompare(journey, left[0].inside({121, 133, 383, 295}), "a snip there works as before");
            expectCardOn(journey, left[0]);
        }
        off.plugIn();
    }
    journey.paper.coverAll();
    const auto again = bothScreens();
    startOn(journey, again[1]);
    const auto button = onTheToolbar(journey, L"Rectangular snip");
    expect(button && isIn(button->place, again[1].area), "once it is on again, the toolbar comes there");
    takeAndCompare(journey, again[1].inside({641, 653, 1012, 905}), "and a snip there is right, pixel by pixel");
    expectCardOn(journey, again[1]);
    sayWhere("the pin", placeOf(pin));
    const Rect back = pictureOfPin(pin, area);
    if (std::ranges::equal(again, screens, {}, &Screen::area, &Screen::area)) {
        expect(back == area, "and the pin is back in its place");
    } else {
        // Windows can leave the first screen smaller than it was. Then the second one lies elsewhere, and so does
        // the pin's old place on it.
        sayWhere("the second screen", again[1].area);
        expect(std::ranges::any_of(again, [&](const Screen& each) { return isIn(back, each.area); }),
               "the screens lie elsewhere now, and the pin is on one of them, as a whole");
    }
    const Rect last = placeOf(pin);
    clickAt(middleOf(last));  // it has the keyboard then
    tap(VK_ESCAPE);
    if (IsWindow(pin) && IsWindowVisible(pin)) {
        glideTo(middleOf(last));
        for (int i = 0; i < 2; ++i) {
            sendMouse(MOUSEEVENTF_LEFTDOWN);
            sendMouse(MOUSEEVENTF_LEFTUP);
            sleepFor(60);
        }
    }
    expect(waitUntil([&] { return !IsWindow(pin) || !IsWindowVisible(pin); }, 3000), "the pin can still be closed");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 4 && std::wstring(argv[1]) == L"clip") {  // it starts itself like this
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        return showMovingClip(false, std::chrono::minutes(2), Point{_wtoi(argv[2]), _wtoi(argv[3])});
    }
    return play(argc, argv,
                {{"A snip on each screen", snipsOnEach},
                 {"Across both screens, and all of the second", snipsAcross},
                 {"A window on the second screen", snipsAWindow},
                 {"The mouse pointer", leavesOutThePointer},
                 {"The cross on each screen", hasTheCross},
                 {"A recording on the second screen", recordsOnTheSecond},
                 {"A recording that goes from one screen to the other", takesTheAreaAlong},
                 {"A pin from one screen to the other, and a screen that goes and comes back", movesAPin}},
                5);
}
