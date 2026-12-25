// Everything about the snip view that isn't a plain drag: its toolbar and its menus with the mouse, and
// then all of it once more with nothing but the keyboard. With the real program on a real screen.
//
//   ToolbarJourney <folder> <Snipping.exe>
//
// It presses keys, moves the mouse and uses the clipboard, so it runs only in Windows Sandbox or on a
// machine of GitHub's that is thrown away afterwards. Anywhere else it refuses to start.
//
// What it leaves in the folder stands in Journey.h.

#include "Journey.h"

#include "core/Settings.h"
#include "settings/SettingsStore.h"

#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

using namespace probe;

namespace {

void openView(const Journey& journey, Point pointer = {960, 700}) {
    glideTo(pointer);
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    sleepFor(300);
}
bool isViewThere() { return seenWindow(L"SnippingView") != nullptr; }

// The next snip into this folder, or nothing if none comes.
class NextIn {
public:
    NextIn(const Journey& journey, fs::path folder) : journey_(journey), folder_(std::move(folder)), before_(journey.filesIn(folder_).size()) {}
    [[nodiscard]] std::optional<Image> picture() const {
        return journey_.waitForFiles(before_ + 1, folder_, 8000) == before_ + 1 ? journey_.pictureIn(journey_.filesIn(folder_).back())
                                                                                : std::nullopt;
    }
    [[nodiscard]] bool hasNone() const {
        sleepFor(1500);
        return journey_.filesIn(folder_).size() == before_;
    }

private:
    const Journey& journey_;
    fs::path folder_;
    std::size_t before_;
};

// 1 is Client work, and 3 is Elsewhere. As if they had been added in the settings.
void numberTheFolders(const Journey& journey) {
    const snip::SettingsStore store(L"Software\\Snipping");
    const snip::FolderSettings before = store.loadFolders();
    snip::FolderSettings now = before;
    now.numbered[0] = journey.saved.wstring();
    now.numbered[2] = journey.elsewhere.wstring();
    store.saveFolders(now, before);
    sleepFor(1000);
}

void looksAtTheMenu(const Journey& journey) {
    int number = 0;
    const auto look = [&](const char* when) {
        ++number;
        int menus = 0;
        for (HWND menu = nullptr; (menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr;) {
            const Rect place = placeOf(menu);
            say("          a menu at %d, %d to %d, %d, visible %d\n", place.left, place.top, place.right, place.bottom, IsWindowVisible(menu));
            ++menus;
        }
        wchar_t kind[64]{};
        GetClassNameW(GetForegroundWindow(), kind, 64);
        const Point at = pointerNow();
        wchar_t under[64]{};
        GetClassNameW(WindowFromPoint({at.x, at.y}), under, 64);
        say("        %d %s: view %d, card %d, menus %d, in front %ls, pointer %d, %d over %ls, %zu files in Client work, %zu Elsewhere\n", number, when,
            isViewThere(), seenWindow(L"SnippingPreview") != nullptr, menus, kind, at.x, at.y, under, journey.filesIn(journey.saved).size(), journey.filesIn(journey.elsewhere).size());
        (void)snip::files::writeNew((journey.results / (std::to_wstring(number + 100) + L".png")).wstring(), snip::files::toPng(pictureOfTheScreen()));
    };
    numberTheFolders(journey);
    const Rect area{300, 310, 560, 480};
    for (int i = 0; i < 4; ++i) {
        say("      round %d\n", i + 1);
        look("before");
        openView(journey);
        look("the view is open");
        clickOnTheToolbar(journey, L"Where snips go");
        const ULONGLONG began = GetTickCount64();
        try {
            const auto line = lineIn(journey, L"Client work");
            say("        the line after %llu ms: \"%ls\" at %d, %d to %d, %d\n", GetTickCount64() - began, line.name.c_str(), line.place.left, line.place.top, line.place.right, line.place.bottom);
            if (i == 3) {
                sleepFor(1000);
            }
            clickAt(middleOf(line.place));
        } catch (const std::exception& error) {
            say("        %s\n", error.what());
        }
        look("clicked on the line");
        sleepFor(500);
        look("half a second later");
        drag({area.left, area.top}, {area.right, area.bottom});
        look("dragged");
        sleepFor(3000);
        look("three seconds later");
        tap(VK_ESCAPE, 2);
        sleepFor(1000);
    }
}

void usesTheMenus(const Journey& journey) {
    numberTheFolders(journey);
    const Rect area{300, 310, 560, 480};
    {
        const NextIn next(journey, journey.saved);
        openView(journey);
        expect(isOwnCross(), "with guide lines the pointer is our own cross as soon as the view is there");
        clickOnTheToolbar(journey, L"Where snips go");
        clickAt(middleOf(lineIn(journey, L"Client work").place));
        sleepFor(500);
        expect(isViewThere(), "the view stays open after a folder was chosen in its menu");
        drag({area.left, area.top}, {area.right, area.bottom});
        const auto picture = next.picture();
        expect(picture && isCutFrom(*picture, area), "and the snip goes there");
    }
    {
        const NextIn next(journey, journey.saved);
        openView(journey);
        clickOnTheToolbar(journey, L"Where snips go");
        clickAt(middleOf(lineIn(journey, L"Clipboard only").place));
        sleepFor(500);
        drag({area.left, area.top}, {area.right, area.bottom});
        expect(next.hasNone(), "Clipboard only in the same menu stops it");
    }

    // The delay
    openView(journey);
    clickOnTheToolbar(journey, L"Delay");
    clickAt(middleOf(lineIn(journey, L"Snip in 3 seconds").place));
    const Time began = snip::now();
    expect(waitUntil([] { return !isViewThere(); }, 1500), "after a delay was chosen, the screen is free");
    expect(waitUntil(isViewThere, 6000), "and then the view comes back");
    const double seconds = std::chrono::duration<double>(snip::now() - began).count();
    say("        after %.1f s\n", seconds);
    expect(seconds > 2.5 && seconds < 4.5, "after about three seconds");
    tap(VK_ESCAPE);
    sleepFor(500);

    // The settings
    openView(journey);
    const auto button = onTheToolbar(journey, L"Full screen snip");
    if (!button) {
        throw Missing("the toolbar isn't there");
    }
    glideTo(middleOf(button->place));
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    clickAt(middleOf(lineIn(journey, L"Settings").place));
    HWND const settings = journey.window(L"SnippingControls", "the settings don't open from the toolbar's menu", 20000);
    expect(!isViewThere(), "the settings open from the toolbar's menu, and the view is closed");
    sleepFor(1000);
    PostMessageW(settings, WM_CLOSE, 0, 0);
    expect(waitUntil([&] { return !IsWindow(settings) || !IsWindowVisible(settings); }), "and they can be closed again");
}

// Its edge has a line on the first pixels of the area and a glow inside it, so a snip could show if any of
// that got into the picture.
void takesOneLikeWindows(const Journey& journey) {
    numberTheFolders(journey);
    const snip::SettingsStore store(L"Software\\Snipping");
    const snip::Settings before = store.load();
    snip::Settings windows = before;
    applyLook(windows, snip::Look::LikeWindows);
    store.save(windows, before);
    sleepFor(1000);
    const Rect area{380, 330, 700, 560};
    {
        const NextIn next(journey, journey.saved);
        openView(journey);
        tap('1');
        drag({area.left, area.top}, {area.right, area.bottom});
        const auto picture = next.picture();
        expect(picture && isCutFrom(*picture, area), "in Like Windows nothing of the edge around the area is in the snip");
    }
    store.save(before, windows);
    sleepFor(1000);
}

void drawsFreely(const Journey& journey) {
    numberTheFolders(journey);
    const NextIn next(journey, journey.saved);
    openView(journey);
    tap('1');
    clickOnTheToolbar(journey, L"Freeform snip");
    const std::vector<Point> corners{{400, 300}, {760, 320}, {700, 620}, {430, 560}};
    glideTo(corners.front());
    press();
    for (std::size_t i = 1; i < corners.size(); ++i) {
        glideTo(corners[i], 400);
    }
    glideTo(corners.front(), 400);
    letGo();
    const auto picture = next.picture();
    if (!expect(picture.has_value(), "a freeform snip is saved")) {
        return;
    }
    const Rect around{400, 300, 760, 620};
    say("        it is %u x %u\n", picture->width(), picture->height());
    expect(std::abs(static_cast<int>(picture->width()) - around.width()) <= 2 && std::abs(static_cast<int>(picture->height()) - around.height()) <= 2,
           "as large as the line that was drawn");
    const auto alphaAt = [&](int x, int y) { return std::to_integer<int>(picture->row(static_cast<std::uint32_t>(y))[static_cast<std::size_t>(x) * 4 + 3]); };
    int wrong = 0;
    for (int y = 60; y < 220; ++y) {
        for (int x = 80; x < 260; ++x) {
            wrong += pixelOf(*picture, x, y) == (colorAt(around.left + x, around.top + y) & 0xFFFFFF) && alphaAt(x, y) == 255 ? 0 : 1;
        }
    }
    say("        %d pixels inside are wrong\n", wrong);
    expect(wrong == 0, "inside it is what was on the screen, pixel by pixel");
    expect(alphaAt(static_cast<int>(picture->width()) - 3, static_cast<int>(picture->height()) - 3) == 0 &&
               alphaAt(3, static_cast<int>(picture->height()) - 3) == 0,
           "and outside of the line there is nothing");
}

void takesAWindow(const Journey& journey) {
    numberTheFolders(journey);
    const Rect place{520, 260, 1130, 690};
    const Paper sheet(place);  // over the other one, and with the same colors in each place
    const NextIn next(journey, journey.saved);
    openView(journey, {300, 800});
    tap('1');
    clickOnTheToolbar(journey, L"Window snip");
    clickAt(middleOf(place));
    const auto picture = next.picture();
    expect(picture && isCutFrom(*picture, place), "a window snip is that window, pixel by pixel");
}

// A key that is held down, which repeats.
void hold(WORD code, int times) {
    for (int i = 0; i < times; ++i) {
        key(code, true);
    }
    key(code, false);
}
void tapInTheToolbar(int button) {
    tap(VK_F6);
    tap(VK_RIGHT, button);
    sleepFor(200);
    tap(VK_RETURN);
}

void usesOnlyKeys(const Journey& journey) {
    numberTheFolders(journey);
    {
        const NextIn next(journey, journey.elsewhere);
        openView(journey, {500, 400});
        tap('3');
        hold(VK_LEFT, 8);
        const Point from = pointerNow();
        tap(VK_RETURN);
        hold(VK_RIGHT, 40);
        hold(VK_DOWN, 30);
        tap(VK_DOWN, 3);
        const Point to = pointerNow();
        tap(VK_RETURN);
        say("        from %d, %d to %d, %d\n", from.x, from.y, to.x, to.y);
        const auto picture = next.picture();
        expect(to.x > from.x + 20 && to.y > from.y + 15 && picture && isCutFrom(*picture, {from.x, from.y, to.x, to.y}),
               "an area chosen with the arrow keys and Enter goes into folder 3, pixel by pixel");
    }
    {
        const NextIn next(journey, journey.elsewhere);
        openView(journey);
        tapInTheToolbar(3);
        const auto picture = next.picture();
        expect(picture && picture->width() == static_cast<unsigned>(GetSystemMetrics(SM_CXSCREEN)) &&
                   picture->height() == static_cast<unsigned>(GetSystemMetrics(SM_CYSCREEN)),
               "F6 goes to the toolbar, and a full screen snip can be chosen there");
    }
    // Number 1 in the middle of a drag
    {
        const NextIn next(journey, journey.saved);
        const Rect area{340, 420, 610, 590};
        openView(journey);
        glideTo({area.left, area.top});
        press();
        glideTo({area.left + 90, area.top + 80});
        tap('1');
        glideTo({area.right, area.bottom});
        letGo();
        const auto picture = next.picture();
        expect(picture && isCutFrom(*picture, area), "a number in the middle of a drag changes the folder and not the area");
    }
    // Keys that the view doesn't use
    {
        openView(journey);
        const int before = journey.paper.keys();
        for (const WORD code : {WORD{'Q'}, WORD{'B'}, WORD{VK_F5}, WORD{VK_DELETE}, WORD{'7'}}) {
            tap(code);
        }
        sleepFor(300);
        expect(isViewThere() && journey.paper.keys() == before, "keys that the view doesn't use do nothing, and the program underneath gets none");
        tap(VK_ESCAPE);
        sleepFor(700);
        expect(journey.paper.keys() == before, "nor the Esc that closes the view");
        clickAt({300, 900});  // another program can have come to the front since the last click
        tap('Q');
        sleepFor(300);
        say("        %d keys before, %d after\n", before, journey.paper.keys());
        expect(journey.paper.keys() == before + 1, "after that the keys are for the program again");
    }
    // The menu for the delay
    openView(journey);
    tapInTheToolbar(7);
    (void)lineIn(journey, L"Snip in 3 seconds");
    tap(VK_DOWN);
    tap(VK_RETURN);
    expect(waitUntil([] { return !isViewThere(); }, 1500) && waitUntil(isViewThere, 6000), "a delay can be chosen with the keyboard");
    tap(VK_ESCAPE);
    sleepFor(700);
}

void savesTheLast(const Journey& journey) {
    numberTheFolders(journey);
    const Rect area{360, 330, 700, 520};
    openView(journey);
    tap('1');
    tap('0');
    {
        const NextIn next(journey, journey.saved);
        drag({area.left, area.top}, {area.right, area.bottom});
        expect(next.hasNone(), "0 leaves the folder, and the snip is only copied");
        tapWith({VK_LWIN, VK_LSHIFT}, 'F');
        const auto picture = next.picture();
        expect(picture && isCutFrom(*picture, area), "Win+Shift+F saves the last snip after all");
    }
    {
        const NextIn next(journey, journey.saved);
        journey.take({410, 350, 640, 500});
        expect(next.hasNone(), "and saving stays off");
    }
    // The folder that is open in File Explorer
    ShellExecuteW(nullptr, L"open", journey.elsewhere.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    HWND const explorer = journey.window(L"CabinetWClass", "File Explorer doesn't open", 20000);
    sleepFor(2000);
    {
        const NextIn next(journey, journey.elsewhere);
        openView(journey);
        tap('E');
        sleepFor(1000);
        drag({area.left, area.top}, {area.right, area.bottom});
        const auto picture = next.picture();
        expect(picture && isCutFrom(*picture, area), "E takes the folder that is open in File Explorer");
    }
    PostMessageW(explorer, WM_CLOSE, 0, 0);
    sleepFor(1000);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (GetEnvironmentVariableW(L"SNIP_STEPS", nullptr, 0) != 0) {
        return play(argc, argv, {{"The menu", looksAtTheMenu}}, 0);
    }
    return play(argc, argv,
                {{"The menus of the toolbar", usesTheMenus},
                 {"An area in Like Windows", takesOneLikeWindows},
                 {"A line drawn by hand", drawsFreely},
                 {"A window", takesAWindow},
                 {"Only the keyboard", usesOnlyKeys},
                 {"Saving the last one, and a folder from File Explorer", savesTheLast}},
                5);
}
