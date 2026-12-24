// Snips from the first key press to the file in the folder, as a person takes them: with real keys, a
// real mouse and the real program on a real screen. At the end it times the program beside Windows'
// own tool.
//
//   SnipJourney <folder> <Snipping.exe>
//
// It presses keys, moves the mouse and uses the clipboard, so it runs only in Windows Sandbox or on a
// machine of GitHub's that is thrown away afterwards. Anywhere else it refuses to start.
//
// What it leaves in the folder stands in Journey.h.

#include "Journey.h"

#include "core/Settings.h"
#include "settings/SettingsStore.h"
#include "win/Handle.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace probe;
using snip::Settings;

namespace {

void takesOne(const Journey& journey) {
    const Rect area{300, 300, 700, 520};
    glideTo({100, 100});  // Windows' picture of the screen has the pointer in it, and a snip hasn't
    const Image screen = pictureOfTheScreen();
    bool isCovered = true;
    for (const Point at : {Point{20, 20}, Point{500, 400}, Point{960, 540}, Point{1500, 300}, Point{1900, 900}}) {
        isCovered = isCovered && pixelOf(screen, at.x, at.y) == (colorAt(at.x, at.y) & 0xFFFFFF);
    }
    expect(isCovered, "the paper covers the screen");
    journey.take(area);
    expect(waitUntil([] { return seenWindow(L"SnippingPreview") != nullptr; }, 3000), "the preview comes");
    sleepFor(500);
    const auto pasted = pictureOnTheClipboard();
    expect(pasted && isAsItWas(*pasted, area, screen), "the snip on the clipboard has the colors that were on the screen");
    expect(pasted && isCutFrom(*pasted, area), "and each pixel comes from its place");
    expect(journey.filesIn(journey.saved).empty(), "and in no folder, because none was chosen");
}

void savesASeries(const Journey& journey) {
    // As from the menu of File Explorer.
    journey.start(std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    sleepFor(1000);
    std::vector<Rect> areas;
    for (int i = 0; i < 20; ++i) {
        areas.push_back({200 + 40 * i, 200 + 15 * i, 420 + 45 * i, 340 + 18 * i});
    }
    const Time began = snip::now();
    for (const Rect& area : areas) {
        journey.take(area, 60);
    }
    say("        20 snips in %.1f s\n", std::chrono::duration<double>(snip::now() - began).count());
    const std::size_t count = journey.waitForFiles(areas.size(), journey.saved);
    say("        %zu files\n", count);
    if (expect(count == areas.size(), "each of 20 quick snips is in the folder")) {
        const auto files = journey.filesIn(journey.saved);
        bool isInOrder = true;
        for (std::size_t i = 0; i < files.size(); ++i) {
            const auto picture = journey.pictureIn(files[i]);
            isInOrder = isInOrder && picture && isCutFrom(*picture, areas[i]);
        }
        expect(isInOrder, "in the order in which they were taken, pixel by pixel");
    }
    // 0 while choosing stops it, and nothing else changes.
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    tap('0');
    drag({300, 300}, {500, 400});
    sleepFor(1500);
    expect(journey.filesIn(journey.saved).size() == count, "0 stops saving");
}

void takesAllOfIt(const Journey& journey) {
    journey.start(std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    sleepFor(1000);
    const auto before = journey.filesIn(journey.saved).size();
    glideTo({900, 600});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    journey.click(journey.window(L"SnippingView", "the view doesn't come"), L"Full screen snip");
    if (expect(journey.waitForFiles(before + 1, journey.saved) == before + 1, "the whole screen is saved")) {
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        const Rect whole{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        // The taskbar lies above the paper.
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const auto wanted = [&](int x, int y) { return snip::capture::toRect(work).contains({x, y}) ? colorAt(x, y) : pixelOf(*picture, x, y); };
        expect(picture && isLike(*picture, whole, "the paper", wanted), "without the toolbar, the preview or the pointer in it");
    }
    // Esc takes nothing.
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    tap(VK_ESCAPE);
    expect(waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 3000), "Esc closes the view");
    sleepFor(700);
    expect(journey.filesIn(journey.saved).size() == before + 1, "and takes nothing");
}

void pinsOne(const Journey& journey) {
    const Rect area{400, 350, 800, 600};
    journey.take(area);
    sleepFor(1000);
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    const Rect place = placeOf(pin);
    const int edge = (place.width() - area.width()) / 2;
    expect(place.left + edge == area.left && place.top + edge == area.top, "the pin lies exactly where it was snipped");
    const Point middle = middleOf(area);
    drag(middle, {middle.x + 200, middle.y + 100});
    const Rect moved = placeOf(pin);
    expect(moved.left == place.left + 200 && moved.top == place.top + 100, "it can be dragged");
    // It is part of the screen, so it is in the next snip.
    const auto before = journey.filesIn(journey.saved).size();
    const Rect around{area.left + 250, area.top + 150, area.left + 450, area.top + 250};
    journey.take(around);
    if (journey.waitForFiles(before + 1, journey.saved) == before + 1) {
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        const Rect shows = around.moved(-200, -100);
        expect(picture && isCutFrom(*picture, shows), "and is in the next snip");
    } else {
        expect(false, "a snip over a pin is saved");
    }
    // Where neither the preview nor anything else lies over it
    glideTo({moved.left + 30, moved.top + 30});
    for (int i = 0; i < 2; ++i) {
        sendMouse(MOUSEEVENTF_LEFTDOWN);
        sendMouse(MOUSEEVENTF_LEFTUP);
        sleepFor(60);
    }
    expect(waitUntil([] { return seenWindow(L"SnippingPin") == nullptr; }, 3000), "a double click closes it");
}

void dragsOutOfThePreview(const Journey& journey) {
    ShellExecuteW(nullptr, L"open", journey.elsewhere.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    HWND const explorer = journey.window(L"CabinetWClass", "File Explorer doesn't open", 20000);
    SetWindowPos(explorer, HWND_TOPMOST, 100, 100, 900, 600, SWP_SHOWWINDOW);  // above the paper
    sleepFor(1500);
    journey.take({1100, 200, 1400, 400});
    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(1500);  // until it is saved
    const Rect place = placeOf(card);
    // The picture is in the lower half of the card, above the buttons.
    const auto buttons = journey.reader.all(card, UIA_ButtonControlTypeId, L"Pin");
    const int above = buttons.empty() ? place.bottom - 60 : buttons.front().place.top - 40;
    const Rect inside = placeOf(explorer);
    drag({middleOf(place).x, above}, {inside.left + inside.width() * 2 / 3, inside.top + inside.height() * 2 / 3}, 900);
    expect(journey.waitForFiles(1, journey.elsewhere, 5000) == 1, "a snip can be dragged from the preview into File Explorer");
    PostMessageW(explorer, WM_CLOSE, 0, 0);
    sleepFor(1000);
}

// ---- Beside Windows' own tool ----

// From S to a window that can be seen, and to a screen that is dimmed.
struct Speed {
    double window = 0;
    double dimmed = 0;
};
// `isSeen` if pictures of the screen show it. Ours is missing from them, so that it is never in a snip.
// It comes with the screen dimmed already, so that is there with the next picture Windows shows.
Speed timeOne(const std::function<bool()>& isThere, bool isSeen) {
    HDC const screen = GetDC(nullptr);
    const Point place{150, 600};  // nothing of either tool ever lies there
    const auto brightness = [&] { return GetGValue(GetPixel(screen, place.x, place.y)); };
    const int bright = brightness();
    key(VK_LWIN, true);
    key(VK_LSHIFT, true);
    sleepFor(100);
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = 'S';
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW('S', MAPVK_VK_TO_VSC));
    const Time began = snip::now();
    const auto since = [&] { return std::chrono::duration<double, std::milli>(snip::now() - began).count(); };
    SendInput(1, &input, sizeof input);
    Speed speed;
    while (since() < 5000 && (speed.window == 0 || speed.dimmed == 0)) {
        if (speed.window == 0 && isThere()) {
            speed.window = since();
        }
        if (!isSeen && speed.window != 0) {
            DwmFlush();
            speed.dimmed = since();
        }
        if (speed.dimmed == 0 && brightness() < bright * 6 / 10) {
            speed.dimmed = since();
        }
    }
    key('S', false);
    key(VK_LSHIFT, false);
    key(VK_LWIN, false);
    ReleaseDC(nullptr, screen);
    sleepFor(600);
    tap(VK_ESCAPE);
    sleepFor(1200);
    return speed;
}

void bringsOneBack(const Journey& journey) {
    const auto before = journey.filesIn(journey.saved).size();
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    const auto button = journey.reader.find(journey.window(L"SnippingView", "the view doesn't come"), UIA_ButtonControlTypeId, L"Full screen snip");
    if (!button) {
        throw Missing("the toolbar isn't there");
    }
    glideTo(middleOf(button->place));
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    glideTo(middleOf(lineIn(journey, L"Recent snips").place));
    // The newest one. Every time has a colon or a point in it, so any line of that menu is one of them.
    Rect list;
    Rect firstLine;
    const bool hasOpened = waitUntil([&] {
        for (HWND menu = nullptr; (menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr;) {
            const auto all = journey.reader.all(menu, UIA_MenuItemControlTypeId);
            if (IsWindowVisible(menu) && !all.empty() && all.front().name != L"Recent snips") {
                list = placeOf(menu);
                firstLine = all.front().place;
                say("        %zu lines, the first \"%ls\"\n", all.size(), all.front().name.c_str());
                expect(all.size() == 10, "the list has the newest ten");
                return true;
            }
        }
        return false;
    }, 4000);
    if (!expect(hasOpened, "the list opens")) {
        tap(VK_ESCAPE, 4);
        return;
    }
    sleepFor(500);
    const Image screen = pictureOfTheScreen();
    (void)snip::files::writeNew((journey.results / L"recent snips.png").wstring(), snip::files::toPng(screen));
    // The paper has another color at nearly every place, and a menu only a few.
    std::set<std::uint32_t> colors;
    for (int y = firstLine.top; y < firstLine.bottom; ++y) {
        for (int x = list.left; x < (list.left + list.right) / 2; ++x) {
            colors.insert(pixelOf(screen, x, y));
        }
    }
    say("        a line is %d high, with %zu colors in its first half\n", firstLine.height(), colors.size());
    expect(firstLine.height() >= 40 && colors.size() > 200, "each has its small picture");
    glideTo({(list.left + list.right) / 2, list.top + 20});
    clickAt({(list.left + list.right) / 2, list.top + 20});
    expect(waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }), "choosing one closes the view");
    HWND const card = journey.window(L"SnippingPreview", "its card doesn't come back");
    expect(journey.reader.find(card, UIA_TextControlTypeId, L"Copied", false).has_value(), "its card comes back and says that it is copied");
    expect(journey.filesIn(journey.saved).size() == before, "and nothing new is saved");
}

std::wstring wordsOnClipboard() {
    std::wstring words;
    if (OpenClipboard(nullptr)) {
        if (HANDLE const data = GetClipboardData(CF_UNICODETEXT)) {
            words = static_cast<const wchar_t*>(GlobalLock(data));
            GlobalUnlock(data);
        }
        CloseClipboard();
    }
    return words;
}

// R takes the last area again, and C copies the color under the pointer.
void pressesItsKeys(const Journey& journey) {
    const Rect area{420, 330, 640, 470};
    auto before = journey.filesIn(journey.saved).size();
    journey.take(area);
    (void)journey.waitForFiles(before + 1, journey.saved);
    before = journey.filesIn(journey.saved).size();
    glideTo({1200, 800});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    tap('R');
    if (expect(journey.waitForFiles(before + 1, journey.saved) == before + 1, "R takes the last area again")) {
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        expect(picture && isCutFrom(*picture, area), "exactly that one");
    }
    const Point at{777, 555};
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    glideTo(at);
    sleepFor(300);  // until the panel shows it
    const Point here = pointerNow();
    tap('C');
    expect(waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 3000), "C closes the view");
    sleepFor(300);
    const std::wstring words = wordsOnClipboard();
    wchar_t wanted[8]{};
    std::swprintf(wanted, std::size(wanted), L"#%06X", colorAt(here.x, here.y) & 0xFFFFFF);
    say("        the clipboard has \"%ls\", and there is %ls\n", words.c_str(), wanted);
    expect(words == wanted, "and has copied the color under the pointer");
    expect(journey.filesIn(journey.saved).size() == before + 1, "without taking a snip");
}

// Copy text in the menu of the card, for something that is written on the screen.
void readsOne(const Journey& journey) {
    HWND const sign = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"Invoice number 48213", WS_POPUP | WS_VISIBLE | SS_CENTERIMAGE,
                                      500, 500, 300, 50, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HFONT const font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SendMessageW(sign, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    UpdateWindow(sign);
    sleepFor(500);
    journey.take({490, 490, 810, 560});
    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(500);
    DestroyWindow(sign);
    DeleteObject(font);
    glideTo(middleOf(placeOf(card)));
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    try {
        clickAt(middleOf(lineIn(journey, L"Copy text").place));
    } catch (const Missing&) {
        say("        this Windows has no text reader, so the menu doesn't offer it\n");
        tap(VK_ESCAPE);
        return;
    }
    const bool isRead = waitUntil([] { return wordsOnClipboard().find(L"48213") != std::wstring::npos; }, 10000);
    say("        read: \"%ls\"\n", wordsOnClipboard().c_str());
    expect(isRead && wordsOnClipboard() == L"Invoice number 48213", "Copy text copies what is written there");
    expect(journey.reader.find(card, UIA_TextControlTypeId, L"Text copied", false).has_value(), "and the card says so");
}

// Show pointer in snips, which is off at first.
void takesThePointer(const Journey& journey) {
    const snip::SettingsStore store(L"Software\\Snipping");
    const Settings before = store.load();
    Settings with = before;
    with.pointerInSnips = true;
    for (const bool isWanted : {true, false}) {
        isWanted ? store.save(with, before) : store.save(before, with);
        sleepFor(800);
        const auto count = journey.filesIn(journey.saved).size();
        glideTo({700, 500});
        sleepFor(400);
        journey.take({600, 400, 900, 640});
        if (journey.waitForFiles(count + 1, journey.saved) != count + 1) {
            throw Missing("the snip isn't saved");
        }
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        int others = 0;
        int elsewhere = 0;
        for (int y = 0; picture && y < 240; ++y) {
            for (int x = 0; x < 300; ++x) {
                const bool isOther = pixelOf(*picture, x, y) != (colorAt(600 + x, 400 + y) & 0xFFFFFF);
                const bool isNear = std::abs(x - 100) < 40 && std::abs(y - 100) < 40;
                others += isOther && isNear ? 1 : 0;
                elsewhere += isOther && !isNear ? 1 : 0;
            }
        }
        say("        %s: %d pixels are others where the pointer was, and %d elsewhere\n", isWanted ? "on" : "off", others, elsewhere);
        expect(picture && elsewhere == 0 && (isWanted ? others > 40 : others == 0), isWanted ? "turned on, the pointer is in the snip" : "turned off, it isn't");
    }
}

// How many pixels of an area are red, as our tools draw at first.
int redIn(const Image& picture, const Rect& area) {
    int red = 0;
    for (int y = area.top; y < area.bottom; ++y) {
        for (int x = area.left; x < area.right; ++x) {
            const std::uint32_t color = pixelOf(picture, x, y);
            red += (color >> 16 & 0xFF) > 0xC0 && (color >> 8 & 0xFF) < 0x50 && (color & 0xFF) < 0x50 ? 1 : 0;
        }
    }
    return red;
}

// If something went wrong, its window would lie over all that comes next, or ask a question.
void closeDrawing() {
    HWND const window = seenWindow(L"SnippingControls");
    if (!window) {
        return;
    }
    say("        the window for drawing was still open\n");
    DWORD id = 0;
    GetWindowThreadProcessId(window, &id);
    const snip::Handle process(OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, id));
    if (process) {
        TerminateProcess(process.get(), 0);
        WaitForSingleObject(process.get(), 5000);
    }
    sleepFor(1000);
}

// An arrow, a box, words and a blur, with the mouse and the keyboard, and then the eraser.
void drawsOnOne(const Journey& journey) {
    const auto before = journey.filesIn(journey.saved).size();
    journey.take({300, 300, 900, 700});
    if (journey.waitForFiles(before + 1, journey.saved) != before + 1) {
        throw Missing("the snip to draw on isn't saved");
    }
    const fs::path file = journey.filesIn(journey.saved).back();
    journey.click(journey.window(L"SnippingPreview", "the preview doesn't come"), L"Draw");
    HWND const window = journey.window(L"SnippingControls", "the window for drawing doesn't come", 20000);
    SetWindowPos(window, HWND_TOPMOST, 60, 60, 1100, 760, SWP_SHOWWINDOW);  // above the paper
    sleepFor(2500);
    const auto sheet = journey.reader.find(window, UIA_ImageControlTypeId, L"Snip");
    if (!sheet) {
        throw Missing("the snip isn't in the window");
    }
    const auto on = [&](int x, int y) { return Point{sheet->place.left + x * sheet->place.width() / 600, sheet->place.top + y * sheet->place.height() / 400}; };
    const auto choose = [&](const wchar_t* tool) {
        const auto button = journey.reader.find(window, UIA_CustomControlTypeId, tool, false);
        if (!button) {
            for (const auto& each : journey.reader.all(window, UIA_CustomControlTypeId)) {
                say("        there is \"%ls\"\n", each.name.c_str());
            }
            throw Missing("a tool is missing");
        }
        clickAt(middleOf(button->place));
        sleepFor(400);
    };
    // Ctrl+Z and Ctrl+Y right after each kind of stroke, without a click in between.
    const auto isOn = [&](const wchar_t* button) {
        const auto found = journey.reader.find(window, UIA_ButtonControlTypeId, button);
        return found && found->isOn;
    };
    for (const auto& [tool, words] : {std::pair{L"Ballpoint pen", "a line with the pen"}, std::pair{L"Arrow", "an arrow"}, std::pair{L"Blur", "a blur"}}) {
        if (std::wstring_view(tool) != L"Ballpoint pen") {  // it is chosen from the start, and a second click opens its colors
            choose(tool);
        }
        drag(on(60, 250), on(260, 340));
        sleepFor(400);
        const bool isDrawn = isOn(L"Undo") && !isOn(L"Redo");
        tapWith({VK_LCONTROL}, 'Z');
        sleepFor(300);
        const bool isBack = !isOn(L"Undo") && isOn(L"Redo");
        tapWith({VK_LCONTROL}, 'Y');
        sleepFor(300);
        const bool isAgain = isOn(L"Undo") && !isOn(L"Redo");
        tapWith({VK_LCONTROL}, 'Z');
        sleepFor(300);
        say("        %s: drawn %d, Ctrl+Z %d, Ctrl+Y %d\n", words, isDrawn, isBack, isAgain);
        expect(isDrawn && isBack && isAgain, "Ctrl+Z and Ctrl+Y right after it");
    }
    choose(L"Arrow");
    glideTo(on(40, 60));
    sleepFor(200);
    CURSORINFO pointer{};
    pointer.cbSize = sizeof pointer;
    GetCursorInfo(&pointer);
    expect(pointer.hCursor == LoadCursorW(nullptr, IDC_CROSS), "the pointer is a cross over the snip");
    drag(on(40, 60), on(200, 60));
    choose(L"Box");
    drag(on(260, 40), on(420, 120));
    choose(L"Text");
    clickAt(on(60, 200));
    sleepFor(500);
    write(L"Look here");
    sleepFor(300);
    tap(VK_ESCAPE);
    choose(L"Blur");
    drag(on(320, 200), on(560, 330));
    sleepFor(700);
    (void)snip::files::writeNew((journey.results / L"drawing.png").wstring(), snip::files::toPng(pictureOfTheScreen()));
    const auto save = [&] {
        const std::uint64_t old = snip::files::stampOf(file.wstring());
        tapWith({VK_LCONTROL}, 'S');
        const bool isNew = waitUntil([&] { return snip::files::stampOf(file.wstring()) != old; }, 10000);
        sleepFor(500);
        return isNew ? journey.pictureIn(file) : std::nullopt;
    };
    const auto drawn = save();
    if (!expect(drawn.has_value(), "Ctrl+S saves the drawing into the same file")) {
        return;
    }
    (void)snip::files::writeNew((journey.results / L"drawn.png").wstring(), snip::files::toPng(*drawn));
    const int arrow = redIn(*drawn, {30, 40, 210, 80});
    const int box = redIn(*drawn, {250, 30, 430, 130});
    const int words = redIn(*drawn, {50, 170, 230, 230});
    say("        red pixels: %d in the arrow, %d in the box, %d in the words\n", arrow, box, words);
    expect(arrow > 500 && box > 1500 && words > 150, "with the arrow, the box and the words");
    int kept = 0;
    for (int y = 205; y < 325; ++y) {
        for (int x = 325; x < 555; ++x) {
            kept += pixelOf(*drawn, x, y) == (colorAt(300 + x, 300 + y) & 0xFFFFFF) ? 1 : 0;
        }
    }
    expect(kept < 200 && pixelOf(*drawn, 590, 390) == (colorAt(890, 690) & 0xFFFFFF), "the blurred place is another, and the rest is as it was");

    choose(L"Eraser");
    clickAt(on(90, 200));  // the words, which Windows' own eraser doesn't know
    sleepFor(300);
    clickAt(on(120, 60));  // the arrow, which it takes only if it is moved over it
    sleepFor(500);
    const auto erased = save();
    expect(erased && redIn(*erased, {50, 170, 230, 230}) == 0, "the eraser takes the words");
    expect(erased && redIn(*erased, {30, 40, 210, 80}) == 0 && redIn(*erased, {250, 30, 430, 130}) > 1500, "and the arrow, and leaves the box");
    drag(on(340, 25), on(340, 60));  // over the edge of the box
    sleepFor(500);
    const auto rubbed = save();
    expect(rubbed && redIn(*rubbed, {250, 30, 430, 130}) == 0, "rubbing over the box takes it too");
    for (int i = 0; i < 10; ++i) {
        tapWith({VK_LCONTROL}, 'Z');
        sleepFor(120);
    }
    const auto undone = save();
    expect(undone && isLike(*undone, {300, 300, 900, 700}, "the paper", colorAt), "Ctrl+Z brings back the snip as it was, pixel by pixel");
    tapWith({VK_LMENU}, VK_F4);
    expect(waitUntil([&] { return !IsWindow(window) || !IsWindowVisible(window); }), "and it closes without a question");
}

void timesBoth() {
    const snip::SettingsStore store(L"Software\\Snipping");
    const Settings ours = store.load();
    Settings windows = ours;
    windows.takeKeys.isOn = false;
    const auto isOursThere = [] { return seenWindow(L"SnippingView") != nullptr; };
    const auto isWindowsThere = [] {
        HWND const window = FindWindowW(L"Windows.UI.Core.CoreWindow", L"Screen Snipping");
        DWORD cloaked = 1;
        return window && SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked == 0;
    };
    std::vector<Speed> speeds[2];
    // In turns, so that both have the same machine.
    for (int i = 0; i < 10; ++i) {
        for (const bool isOurs : {true, false}) {
            isOurs ? store.save(ours, windows) : store.save(windows, ours);
            sleepFor(600);
            speeds[isOurs ? 0 : 1].push_back(timeOne(isOurs ? std::function<bool()>(isOursThere) : isWindowsThere, !isOurs));
        }
    }
    store.save(ours, windows);
    const auto tell = [](const char* whose, std::vector<Speed> all) {
        for (const auto& [what, which] : {std::pair{"window there", &Speed::window}, std::pair{"screen dimmed", &Speed::dimmed}}) {
            std::ranges::sort(all, {}, which);
            say("        %-14s %-14s first quarter %.0f ms, middle %.0f ms, slowest %.0f ms\n", whose, what, all[all.size() / 4].*which,
                all[all.size() / 2].*which, all.back().*which);
        }
        return all;
    };
    const auto own = tell("ours", speeds[0]);
    const auto theirs = tell("Windows'", speeds[1]);
    expect(own[own.size() / 2].dimmed > 0 && own[own.size() / 2].dimmed < theirs[theirs.size() / 2].dimmed, "ours is quicker than Windows' own");
}

// Such a machine starts with a very small one, on which our windows would lie over each other.
}  // namespace

int wmain(int argc, wchar_t** argv) {
    return play(argc, argv,
                {{"One snip", takesOne},
                 {"A quick series into a folder", savesASeries},
                 {"The whole screen, and nothing", takesAllOfIt},
                 {"A pin", pinsOne},
                 {"From the preview into File Explorer", dragsOutOfThePreview},
                 {"One of the recent snips", bringsOneBack},
                 {"The same area, and a color", pressesItsKeys},
                 {"Drawing",
                  [](const Journey& journey) {
                      try {
                          drawsOnOne(journey);
                      } catch (const Missing&) {
                          closeDrawing();
                          throw;
                      }
                      closeDrawing();
                  }},
                 {"What is written on a snip", readsOne},
                 {"The pointer", takesThePointer},
                 {"Beside Windows' own tool, in turns", [](const Journey&) { timesBoth(); }}},
                20);
}
