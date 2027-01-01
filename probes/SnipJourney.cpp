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
#include "SnipSpeed.h"

#include "core/Settings.h"
#include "settings/SettingsStore.h"
#include "win/Handle.h"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <tuple>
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
    journey.saveInto(journey.saved);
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

// The whole main screen. The taskbar lies above the paper.
bool isAllOfThePaper(const Image& snip) {
    const Rect work = workArea();
    const Rect whole{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    return isLike(snip, whole, "the paper", [&](int x, int y) { return work.contains({x, y}) ? colorAt(x, y) : pixelOf(snip, x, y); });
}

void takesAllOfIt(const Journey& journey) {
    journey.saveInto(journey.saved);
    const auto before = journey.filesIn(journey.saved).size();
    glideTo({900, 600});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    journey.click(journey.window(L"SnippingView", "the view doesn't come"), L"Full screen snip");
    if (expect(journey.waitForFiles(before + 1, journey.saved) == before + 1, "the whole screen is saved")) {
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        expect(picture && isAllOfThePaper(*picture), "without the toolbar, the preview or the pointer in it");
    }
    // Esc takes nothing.
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    tap(VK_ESCAPE);
    expect(waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 3000), "Esc closes the view");
    sleepFor(700);
    expect(journey.filesIn(journey.saved).size() == before + 1, "and takes nothing");
}

// The view only fades then, and nothing may wait for it.
void letsGoAtOnce(const Journey& journey) {
    const Point at{900, 600};
    const auto paper = [&] { return FindWindowW(L"ProbePaper", nullptr); };
    glideTo(at);
    const auto under = [&] { return WindowFromPoint({at.x, at.y}); };
    HCURSOR const arrow = shownPointer();
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    HWND const view = journey.window(L"SnippingView", "the view doesn't come");
    sleepFor(600);
    expect(under() == view && shownPointer() != arrow, "the mouse is for the view");
    key(VK_ESCAPE, true);
    const Time began = snip::now();
    const auto since = [&] { return std::chrono::duration<double, std::milli>(snip::now() - began).count(); };
    const bool isThrough = waitUntil([&] { return under() == paper(); }, 1000);
    const double through = since();
    DWORD cloaked = 0;
    DwmGetWindowAttribute(view, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    const bool isArrow = waitUntil([&] { return shownPointer() == arrow; }, 1000);
    say("        after Esc the mouse is for the paper within %.0f ms, with the view %s, and the pointer is an arrow within %.0f ms\n", through,
        cloaked ? "gone" : "still fading", since());
    key(VK_ESCAPE, false);
    expect(isThrough && through < 100, "and for what lies there right after Esc");
    expect(isArrow, "with its pointer");
    expect(waitUntil([&] {
        DwmGetWindowAttribute(view, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        return cloaked != 0;
    }, 1000), "the view is gone a moment later");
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
    HWND const shadow = seenWindow(L"SnippingPinShadow");
    const Rect around = shadow ? placeOf(shadow) : Rect{};
    expect(around.left < moved.left && around.right - moved.right == moved.left - around.left && around.bottom - moved.bottom == moved.top - around.top,
           "and its shadow goes with it");
    // It is part of the screen, so it is in the next snip.
    const auto before = journey.filesIn(journey.saved).size();
    const Rect overIt{area.left + 250, area.top + 150, area.left + 450, area.top + 250};
    journey.take(overIt);
    if (journey.waitForFiles(before + 1, journey.saved) == before + 1) {
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        const Rect shows = overIt.moved(-200, -100);
        expect(picture && isCutFrom(*picture, shows), "and is in the next snip");
    } else {
        expect(false, "a snip over a pin is saved");
    }
    // Where neither the preview nor anything else lies over it
    const Point corner{moved.left + 30, moved.top + 30};
    glideTo(corner);
    for (int i = 0; i < 2; ++i) {
        sendMouse(MOUSEEVENTF_LEFTDOWN);
        sendMouse(MOUSEEVENTF_LEFTUP);
    }
    const Time began = snip::now();
    const bool isThrough = waitUntil([&] { return WindowFromPoint({corner.x, corner.y}) == FindWindowW(L"ProbePaper", nullptr); }, 3000);
    say("        after a double click on it the mouse is for the paper within %.0f ms\n",
        std::chrono::duration<double, std::milli>(snip::now() - began).count());
    expect(waitUntil([] { return seenWindow(L"SnippingPin") == nullptr; }, 3000), "a double click closes it");
    expect(isThrough && !IsWindow(shadow), "with its shadow, and the mouse is for what lies there");
}

// Pressed by mistake, so the pointer goes off the card before the button is let go.
void letsGoBesideTheCard(const Journey& journey) {
    journey.take({400, 350, 800, 420});  // so low that the card grows as its buttons come
    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(1000);  // it slides in
    const auto height = [&] { return placeOf(card).height(); };
    const int rest = height();
    glideTo(middleOf(placeOf(card)));
    expect(waitUntil([&] { return height() > rest; }, 2000), "the buttons are there while the pointer is on the card");
    const auto pin = journey.reader.find(card, UIA_ButtonControlTypeId, L"Pin");
    if (!expect(pin.has_value(), "one of them is Pin")) {
        return;
    }
    glideTo(middleOf(pin->place));
    press();
    glideTo({600, 600});
    letGo();
    expect(waitUntil([&] { return height() == rest; }, 2000), "let go beside the card, they go");
    expect(seenWindow(L"SnippingPin") == nullptr && seenWindow(L"SnippingPreview") == card, "and nothing is pinned");
    expect(waitUntil([] { return seenWindow(L"SnippingPreview") == nullptr; }, 20000), "the card goes after its time");
}

// The same menu from the three dots on the card and from a click with the right button on its pin.
void usesTheMenu(const Journey& journey) {
    const auto keep = [&](const wchar_t* name) {
        (void)snip::files::writeNew((journey.results / name).wstring(), snip::files::toPng(pictureOfTheScreen()));
    };
    // In Windows' own window, which comes above everything and has the keys. Then they are back where they were.
    const auto saveAs = [&](const wchar_t* name, const char* what) {
        const fs::path file = journey.elsewhere / name;
        std::error_code error;
        fs::remove(file, error);
        HWND const before = GetForegroundWindow();
        clickAt(middleOf(lineIn(journey, L"Save as").place));
        HWND const window = journey.window(L"#32770", "Windows' own window for saving doesn't come");
        sleepFor(1000);
        const Rect place = placeOf(window);
        const Point middle = middleOf(place);
        expect(GetForegroundWindow() == window && GetAncestor(WindowFromPoint({middle.x, middle.y}), GA_ROOT) == window, "Save as opens it in front of everything");
        write(file.wstring());
        tap(VK_RETURN);
        expect(waitUntil([&] { return fs::exists(file, error); }, 10000), what);
        sleepFor(500);
        const auto bytes = snip::files::readWhole(file.wstring());
        fs::remove(file, error);  // others count what is in this folder
        expect(waitUntil([&] { return GetForegroundWindow() == before; }, 2000), "and the keys are where they were");
        return bytes ? std::to_integer<int>(bytes->front()) : 0;
    };
    journey.take({400, 350, 800, 600});
    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(1000);
    journey.click(card, L"See more");
    (void)lineIn(journey, L"Share");
    keep(L"the menu of the card.png");
    expect(saveAs(L"From the card.jpg", "the snip is saved as a JPG") == 0xFF, "which it is");

    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    const auto openMenu = [&] {
        glideTo(middleOf(placeOf(pin)));
        sendMouse(MOUSEEVENTF_RIGHTDOWN);
        sendMouse(MOUSEEVENTF_RIGHTUP);
        (void)lineIn(journey, L"Share");
    };
    openMenu();
    keep(L"the menu of the pin.png");
    expect(saveAs(L"From the pin.gif", "and from its pin as a GIF") == 'G', "which it is too");
    openMenu();
    clickAt(middleOf(lineIn(journey, L"Print").place));
    HWND printing = nullptr;
    if (waitUntil([&] { return (printing = seenWindow(L"NativeHWNDHost")) != nullptr; }, 15000)) {
        sleepFor(1500);
        const Rect both = placeOf(printing).intersected(placeOf(pin));
        const Point at = middleOf(both);
        expect(!both.empty() && GetAncestor(WindowFromPoint({at.x, at.y}), GA_ROOT) == printing && GetForegroundWindow() == printing, "Print opens Windows' own window above the pin");
        keep(L"printing a pin.png");
        PostMessageW(printing, WM_CLOSE, 0, 0);
        expect(waitUntil([&] { return !IsWindow(printing); }, 5000), "which closes");
    } else {
        say("        this Windows can't print pictures\n");
        tap(VK_RETURN);  // the message that says so
    }
    for (int i = 0; i < 2; ++i) {
        glideTo({middleOf(placeOf(pin)).x + 4 * i, middleOf(placeOf(pin)).y});
    }
    for (int i = 0; i < 2; ++i) {
        sendMouse(MOUSEEVENTF_LEFTDOWN);
        sendMouse(MOUSEEVENTF_LEFTUP);
    }
    expect(waitUntil([] { return seenWindow(L"SnippingPin") == nullptr; }, 3000), "the pin closes");
}

// Windows doesn't say when a finger goes, and leaves the pointer where it was.
void tapsTheCard(const Journey& journey) {
    journey.take({400, 350, 800, 420});
    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(1000);
    const auto height = [&] { return placeOf(card).height(); };
    const int rest = height();
    Journey::pointAtTheCard();
    const auto pin = needed(journey.reader.find(card, UIA_ButtonControlTypeId, L"Pin"), "there is no Pin");
    glideTo({600, 600});
    waitUntil([&] { return height() == rest; }, 2000);

    expect(tapWithAFinger(middleOf(pin.place)), "Windows plays a finger");
    expect(waitUntil([] { return seenWindow(L"SnippingPin") != nullptr; }, 2000), "a finger on Pin pins the snip");
    sleepFor(500);
    expect(height() > rest, "the buttons stay for the next tap");
    if (HWND const pinned = seenWindow(L"SnippingPin")) {
        PostMessageW(pinned, WM_CLOSE, 0, 0);
    }
    expect(waitUntil([] { return seenWindow(L"SnippingPreview") == nullptr; }, 20000), "and the card goes after its time, although nothing else was touched");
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

// ---- What comes after a snip ----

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

// What only Windows' own ink could get in the way of, with a pen in hand: the wheel, the right button, and Shift.
void usesThePen(const Journey& journey, HWND window, const std::function<Point(int, int)>& on) {
    const auto percent = [&] {
        const auto button = journey.reader.find(window, UIA_ButtonControlTypeId, L"Zoom, ", false);
        return button ? button->name : std::wstring{};
    };
    // Beside the snip, where it comes only once it is larger.
    const auto colorBeside = [&] {
        const Point beside = on(-40, 200);
        return pixelOf(pictureOfTheScreen(), beside.x, beside.y);
    };
    glideTo(on(300, 200));
    const std::uint32_t room = colorBeside();
    key(VK_LCONTROL, true);
    sendMouse(MOUSEEVENTF_WHEEL, {}, WHEEL_DELTA);
    sleepFor(400);
    key(VK_LCONTROL, false);
    const std::wstring larger = percent();
    const std::uint32_t covered = colorBeside();
    tapWith({VK_LCONTROL}, '1');
    sleepFor(400);
    say("        the wheel makes it %ls, and Ctrl+1 %ls\n", larger.c_str(), percent().c_str());
    expect(larger == L"Zoom, 200%" && percent() == L"Zoom, 100%", "Ctrl and the wheel zoom while a pen is in hand");
    expect(covered != room && colorBeside() == room, "and the snip really gets larger, and is as it was again");

    const auto isMenuOpen = [&](int longestMs) { return waitUntil([&] { return inAnyList(journey.reader, window, L"Rotate").has_value(); }, longestMs); };
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sleepFor(60);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    const bool opens = isMenuOpen(4000);
    sleepFor(400);
    tap(VK_ESCAPE);
    sleepFor(600);
    expect(opens && !isMenuOpen(0), "a right-click opens the menu once, and draws nothing");

    key(VK_LSHIFT, true);
    drag(on(60, 380), on(260, 372));
    key(VK_LSHIFT, false);
    sleepFor(500);
    const Image screen = pictureOfTheScreen();
    const Point from = on(80, 380);
    const Point to = on(240, 380);
    int straight = 0;
    for (int x = from.x; x < to.x; ++x) {
        const std::uint32_t color = pixelOf(screen, x, from.y);
        straight += (color >> 16) > 0xC0 && (color >> 8 & 0xFF) < 0x50 ? 1 : 0;
    }
    expect(straight == to.x - from.x, "with Shift the line is straight");
    tapWith({VK_LCONTROL}, 'Z');
    sleepFor(300);
}

// Whoever wants fewer tools, or all of them, finds that in the window itself. What is drawn stays.
void changesTheMode(const Journey& journey, HWND window) {
    for (const auto& [mode, tool, kind] : {std::tuple{L"Easy mode", L"Ballpoint pen", UIA_CustomControlTypeId}, std::tuple{L"Pro mode", L"Arrow", UIA_ButtonControlTypeId}}) {
        journey.changeMode(window, mode);
        const bool isThere = journey.reader.find(window, kind, tool, false).has_value();
        (void)snip::files::writeNew((journey.results / (std::wstring(L"drawing in ") + mode + L".png")).wstring(), snip::files::toPng(pictureOfTheScreen()));
        say("        %ls\n", mode);
        expect(isThere, "the menu changes the mode");
    }
}

// An arrow, a box, words and a blur, with the mouse and the keyboard. Then what is there is changed, and erased.
void drawsOnOne(const Journey& journey) {
    const snip::SettingsStore store(L"Software\\Snipping");
    const Settings easy = store.load();
    Settings pro = easy;
    pro.proDrawing = true;
    store.save(pro, easy);
    const auto before = journey.filesIn(journey.saved).size();
    journey.take({300, 300, 900, 700});
    if (journey.waitForFiles(before + 1, journey.saved) != before + 1) {
        throw Missing("the snip to draw on isn't saved");
    }
    const fs::path file = journey.filesIn(journey.saved).back();
    journey.click(journey.window(L"SnippingPreview", "the preview doesn't come"), L"Draw");
    const WithoutPaper withoutPaper;  // it stays where it opens, as for a person
    HWND const window = journey.window(L"SnippingControls", "the window for drawing doesn't come", 20000);
    sleepFor(2500);
    const auto sheet = journey.reader.find(window, UIA_ImageControlTypeId, L"Snip");
    if (!sheet) {
        throw Missing("the snip isn't in the window");
    }
    // It stands in the middle of its place, as large as it is.
    const Point middle = middleOf(sheet->place);
    const auto on = [&](int x, int y) { return Point{middle.x - 300 + x, middle.y - 200 + y}; };
    const auto choose = [&](const wchar_t* tool) {
        const auto button = journey.reader.find(window, UIA_ButtonControlTypeId, tool);
        if (!button) {
            for (const auto& each : journey.reader.all(window, UIA_ButtonControlTypeId)) {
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
    for (const auto& [tool, words] : {std::pair{L"Pen", "a line with the pen"}, std::pair{L"Arrow", "an arrow"}, std::pair{L"Blur part of the picture", "a blur"}}) {
        if (std::wstring_view(tool) != L"Pen") {  // it is chosen from the start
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
    choose(L"Pen");
    usesThePen(journey, window, on);
    choose(L"Arrow");
    glideTo(on(40, 60));
    sleepFor(200);
    expect(isOwnCross(), "the pointer is our own cross over the snip");
    drag(on(40, 60), on(200, 60));
    choose(L"Box");
    drag(on(260, 40), on(420, 120));
    choose(L"Add text");
    clickAt(on(60, 200));
    sleepFor(500);
    write(L"Look here");
    sleepFor(300);
    tap(VK_ESCAPE);
    choose(L"Blur part of the picture");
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

    choose(L"Choose");
    drag(on(260, 60), on(280, 80));  // the box, by its edge
    sleepFor(300);
    tapWith({VK_LSHIFT}, VK_RIGHT);
    sleepFor(300);
    const auto moved = save();
    expect(moved && redIn(*moved, {250, 30, 286, 150}) == 0 && std::abs(redIn(*moved, {280, 50, 460, 150}) - box) < 100,
           "with Choose the box is dragged, and goes on with Shift and an arrow key");
    drag(on(450, 140), on(612, 140));  // its corner, out of the snip
    sleepFor(300);
    drag(on(612, 140), on(430, 140));  // where it can still be taken
    sleepFor(300);
    const auto resized = save();
    expect(resized && redIn(*resized, {440, 50, 600, 150}) == 0 && redIn(*resized, {280, 50, 440, 150}) > 1500,
           "a corner that is dragged out of the snip can be taken there and brought back");
    glideTo(on(90, 200));
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sleepFor(60);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    const auto duplicate = inAnyList(journey.reader, window, L"Duplicate");
    if (!duplicate) {
        throw Missing("the menu of a mark doesn't come");
    }
    sleepFor(400);  // it is there before it can be seen
    (void)snip::files::writeNew((journey.results / L"drawing with a menu.png").wstring(), snip::files::toPng(pictureOfTheScreen()));
    clickAt(middleOf(duplicate->place));
    sleepFor(400);
    const auto doubled = save();
    expect(doubled && redIn(*doubled, {50, 170, 250, 250}) > words * 5 / 4, "a right-click offers Duplicate, and the words are there twice");
    tap(VK_DELETE);
    sleepFor(300);
    const auto single = save();
    expect(single && redIn(*single, {50, 170, 230, 230}) == words, "Delete takes the copy, which is chosen");
    changesTheMode(journey, window);

    choose(L"Eraser");
    clickAt(on(90, 200));  // the words
    sleepFor(300);
    clickAt(on(120, 60));  // the arrow
    sleepFor(500);
    const auto erased = save();
    expect(erased && redIn(*erased, {50, 170, 230, 230}) == 0, "the eraser takes the words");
    expect(erased && redIn(*erased, {30, 40, 210, 80}) == 0 && redIn(*erased, {280, 50, 460, 150}) > 1500, "and the arrow, and leaves the box");
    drag(on(370, 45), on(370, 80));  // over the edge of the box
    sleepFor(500);
    const auto rubbed = save();
    expect(rubbed && redIn(*rubbed, {280, 50, 460, 150}) == 0, "rubbing over the box takes it too");
    for (int i = 0; i < 20; ++i) {
        tapWith({VK_LCONTROL}, 'Z');
        sleepFor(120);
    }
    const auto undone = save();
    expect(undone && isLike(*undone, {300, 300, 900, 700}, "the paper", colorAt), "Ctrl+Z brings back the snip as it was, pixel by pixel");

    const fs::path named = journey.elsewhere / L"By name.png";
    std::error_code error;
    fs::remove(named, error);
    tapWith({VK_LCONTROL, VK_LSHIFT}, 'S');
    (void)journey.window(L"#32770", "Windows' own window for saving doesn't come");
    sleepFor(1000);
    write(named.wstring());  // over the name that it offers, which is marked
    tap(VK_RETURN);
    const bool isNamed = waitUntil([&] { return fs::exists(named, error); }, 10000);
    sleepFor(500);
    const auto byName = isNamed ? journey.pictureIn(named) : std::nullopt;
    expect(byName && isLike(*byName, {300, 300, 900, 700}, "the paper", colorAt), "Ctrl+Shift+S saves it under a name that is chosen in Windows' own window");
    fs::remove(named, error);  // others count what is in this folder
    tapWith({VK_LMENU}, VK_F4);
    expect(waitUntil([&] { return !IsWindow(window) || !IsWindowVisible(window); }), "and it closes without a question");
    store.save(easy, store.load());
}

// From one window for drawing into the next one: with a new snip, and with a file. Each stands where the one before
// stood, as if it were the same.
void goesOnInTheNextWindow(const Journey& journey) {
    const auto before = journey.filesIn(journey.saved).size();
    journey.take({300, 300, 900, 700});
    if (journey.waitForFiles(before + 1, journey.saved) != before + 1) {
        throw Missing("the snip to draw on isn't saved");
    }
    const fs::path file = journey.filesIn(journey.saved).back();
    journey.click(journey.window(L"SnippingPreview", "the preview doesn't come"), L"Draw");
    const WithoutPaper withoutPaper;
    HWND const first = journey.window(L"SnippingControls", "the window for drawing doesn't come", 20000);
    sleepFor(2000);
    const Rect place = placeOf(first);
    const auto isNext = [&](HWND old, const char* what) {
        HWND next = nullptr;
        const bool came = waitUntil([&] { return (next = seenWindow(L"SnippingControls")) != nullptr && next != old && !IsWindow(old); }, 20000);
        expect(came, what);
        sleepFor(1500);
        const Rect there = next ? placeOf(next) : Rect{};
        say("        it was at %d, %d with %d x %d, and the next one is at %d, %d with %d x %d\n", place.left, place.top, place.width(), place.height(), there.left,
            there.top, there.width(), there.height());
        expect(there == place, "right where the one before stood");
        return next;
    };

    tapWith({VK_LCONTROL}, 'N');
    (void)journey.window(L"SnippingView", "Ctrl+N doesn't dim the screen");
    expect(!IsWindowVisible(first), "Ctrl+N dims the screen, and the window is out of the way");
    sleepFor(500);
    tap(VK_ESCAPE);
    expect(waitUntil([&] { return IsWindowVisible(first) && GetForegroundWindow() == first; }), "Esc brings it back to the front");
    sleepFor(500);
    tapWith({VK_LCONTROL}, 'N');
    (void)journey.window(L"SnippingView", "Ctrl+N doesn't dim the screen again");
    drag({400, 320}, {700, 520}, 300);
    HWND const second = isNext(first, "the new snip has a window, and the old one is gone");
    expect(!seenWindow(L"SnippingPreview"), "and no card as well");
    (void)snip::files::writeNew((journey.results / L"next window.png").wstring(), snip::files::toPng(pictureOfTheScreen()));
    expect(journey.waitForFiles(before + 2, journey.saved) == before + 2, "it goes into the folder like any other");

    tapWith({VK_LCONTROL}, 'O');
    (void)journey.window(L"#32770", "Windows' own window for opening doesn't come");
    sleepFor(1000);
    write(file.wstring());
    tap(VK_RETURN);
    HWND const third = isNext(second, "Ctrl+O opens a file in a window of its own");
    const auto sheet = journey.reader.find(third, UIA_ImageControlTypeId, L"Snip");
    expect(sheet && std::abs(sheet->place.width() * 400 - sheet->place.height() * 600) < 1200, "and it is that one");
    tapWith({VK_LMENU}, VK_F4);
    expect(waitUntil([&] { return !IsWindow(third); }), "which closes without a question");
    sleepFor(500);
    expect(journey.filesIn(journey.saved).size() == before + 2, "and leaves nothing new in the folder");
}

void putOnTheClipboard(const std::wstring& words) {
    for (int i = 0; i < 50 && !OpenClipboard(nullptr); ++i) {
        sleepFor(20);
    }
    EmptyClipboard();
    const std::size_t bytes = (words.size() + 1) * sizeof(wchar_t);
    HGLOBAL const memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (void* const to = memory ? GlobalLock(memory) : nullptr) {
        std::memcpy(to, words.c_str(), bytes);
        GlobalUnlock(memory);
        SetClipboardData(CF_UNICODETEXT, memory);  // it belongs to Windows now
    }
    CloseClipboard();
}

// In Easy mode what is drawn goes to the clipboard by itself, as in Windows' own window. Not over something else.
void keepsTheClipboardUpToDate(const Journey& journey) {
    journey.take({300, 300, 900, 700});
    journey.click(journey.window(L"SnippingPreview", "the preview doesn't come"), L"Draw");
    const WithoutPaper withoutPaper;
    HWND const window = journey.window(L"SnippingControls", "the window for drawing doesn't come", 20000);
    sleepFor(2500);
    const auto sheet = journey.reader.find(window, UIA_ImageControlTypeId, L"Snip");
    if (!sheet || !journey.reader.find(window, UIA_CustomControlTypeId, L"Ballpoint pen", false)) {
        throw Missing("the window for drawing isn't in Easy mode");
    }
    const Point middle = middleOf(sheet->place);
    const auto red = [] {
        const auto picture = pictureOnTheClipboard();
        return picture && picture->width() == 600 && picture->height() == 400 ? redIn(*picture, {0, 0, 600, 400}) : -1;
    };
    expect(red() == 0, "the snip is on the clipboard without a line");
    const auto drawLine = [&](int down) { drag({middle.x - 200, middle.y + down}, {middle.x + 200, middle.y + down + 20}); };
    const auto sinceNow = [&red](const auto& happens) {
        const auto began = snip::now();
        const bool has = waitUntil(happens, 5000);
        say("        after %.0f ms, with %d red pixels\n", std::chrono::duration<double, std::milli>(snip::now() - began).count(), red());
        return has;
    };
    drawLine(-60);
    expect(sinceNow([&] { return red() > 300; }), "a line is on the clipboard by itself");
    tapWith({VK_LCONTROL}, 'Z');
    expect(sinceNow([&] { return red() == 0; }), "and Ctrl+Z takes it from there too");
    tapWith({VK_LCONTROL}, 'Y');
    expect(sinceNow([&] { return red() > 300; }), "and Ctrl+Y brings it back");

    putOnTheClipboard(L"Something else");
    drawLine(60);
    sleepFor(2000);
    expect(wordsOnClipboard() == L"Something else", "what somebody has copied since stays");
    tapWith({VK_LCONTROL}, 'C');
    expect(sinceNow([&] { return red() > 600; }), "until Ctrl+C");
    const int withTwo = red();
    drawLine(0);
    expect(sinceNow([&] { return red() > withTwo + 300; }), "and from then on the next line goes there again");
    for (int i = 0; i < 6; ++i) {
        tapWith({VK_LCONTROL}, 'Z');
        sleepFor(200);
    }
    tapWith({VK_LMENU}, VK_F4);
    expect(waitUntil([&] { return !IsWindow(window); }), "with everything undone it closes without a question");
}

// Whatever happens, no window for drawing stays.
Step drawing(const char* name, void (*step)(const Journey&)) {
    return {name, [step](const Journey& journey) {
                try {
                    step(journey);
                } catch (const Missing&) {
                    closeDrawing();
                    throw;
                }
                closeDrawing();
            }};
}

// ---- What is ours and lies on the screen isn't in a snip, but a pin is, see pinsOne()

// The next snip into the folder. If it has more than the paper in it, it stays beside the other results.
class NextSnip {
public:
    explicit NextSnip(const Journey& journey) : journey_(journey), before_(journey.filesIn(journey.saved).size()) {}

    bool hasOnlyThePaper(const wchar_t* name, const std::function<bool(const Image&)>& isPaper, std::size_t count = 1) const {
        if (journey_.waitForFiles(before_ + count, journey_.saved) != before_ + count) {
            throw Missing("a snip isn't saved");
        }
        const fs::path file = journey_.filesIn(journey_.saved).back();
        const auto picture = journey_.pictureIn(file);
        if (picture && isPaper(*picture)) {
            return true;
        }
        std::error_code error;
        fs::copy_file(file, journey_.results / (std::wstring(L"with ") + name + L" in it.png"), fs::copy_options::overwrite_existing, error);
        return false;
    }
    bool hasOnlyThePaper(const wchar_t* name, const Rect& area, std::size_t count = 1) const {
        return hasOnlyThePaper(name, [&](const Image& picture) { return isCutFrom(picture, area); }, count);
    }

private:
    const Journey& journey_;
    std::size_t before_;
};

// Somebody in a hurry.
void takeQuickly(const Journey& journey, const Rect& area) {
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    glideTo({area.left, area.top}, 80);
    press();
    glideTo({area.right, area.bottom}, 80);
    letGo();
}

Rect cornerOfTheCard() {
    const Rect work = workArea();
    return {work.right - 700, work.bottom - 600, work.right - 4, work.bottom};
}
bool isCardThere() {
    HWND const card = seenWindow(L"SnippingPreview");
    const Rect place = card ? placeOf(card) : Rect{};
    return !place.empty() && place.intersected(cornerOfTheCard()) == place;
}

// Two snips within two seconds, the second over the lower right corner, where the card of the first one is.
void leavesOutTheCard(const Journey& journey) {
    journey.saveInto(journey.saved);
    constexpr int Rounds = 10;
    int covered = 0;
    int clean = 0;
    double longest = 0;
    for (int i = 0; i < Rounds; ++i) {
        const NextSnip next(journey);
        const Time began = snip::now();
        takeQuickly(journey, {300 + 20 * i, 200, 520 + 20 * i, 330});
        if (i % 2 == 0) {  // in the other rounds it is still on its way
            covered += waitUntil(isCardThere, 3000) ? 1 : 0;
        }
        takeQuickly(journey, cornerOfTheCard());
        longest = std::max(longest, std::chrono::duration<double>(snip::now() - began).count());
        clean += next.hasOnlyThePaper(L"the card", cornerOfTheCard(), 2) ? 1 : 0;
        journey.click(journey.window(L"SnippingPreview", "the preview doesn't come"), L"Close");
        waitUntil([] { return seenWindow(L"SnippingPreview") == nullptr; });
    }
    say("        two snips took %.1f s at most, and %d of %d are clean\n", longest, clean, Rounds);
    expect(covered == Rounds / 2, "the card of the first snip is there when the second one begins");
    expect(longest < 2, "within two seconds");
    expect(clean == Rounds, "and never in it");
}

// 9 has no folder, and a line below the toolbar says so.
void leavesOutTheToolbar(const Journey& journey) {
    journey.saveInto(journey.saved);
    int clean = 0;
    int whole = 0;
    constexpr int Rounds = 3;
    for (int i = 0; i < Rounds; ++i) {
        const auto openAndPressNine = [&] {
            glideTo({900, 600}, 80);
            tapWith({VK_LWIN, VK_LSHIFT}, 'S');
            (void)journey.window(L"SnippingView", "the view doesn't come");
            tap('9');
            sleepFor(300);
        };
        const Rect top{560, 0, 1360, 240};
        const NextSnip first(journey);
        openAndPressNine();
        drag({top.left, top.top}, {top.right, top.bottom});
        clean += first.hasOnlyThePaper(L"the toolbar", top) ? 1 : 0;
        // All of it at once, right after the line was there, and with the card of the snip before
        const NextSnip second(journey);
        openAndPressNine();
        tap(VK_ESCAPE);
        waitUntil([] { return seenWindow(L"SnippingView") == nullptr; });
        tapWith({VK_LWIN, VK_LSHIFT}, 'S');
        journey.click(journey.window(L"SnippingView", "the view doesn't come"), L"Full screen snip");
        whole += second.hasOnlyThePaper(L"something of ours", isAllOfThePaper) ? 1 : 0;
    }
    expect(clean == Rounds, "neither the toolbar nor the line below it is in a snip over them");
    expect(whole == Rounds, "nor in one of the whole screen, and the card isn't either");
}

// Whatever happens, it doesn't go on in what comes next.
class Recording {
public:
    Recording(const Journey& journey, const Rect& area) {
        tapWith({VK_LWIN, VK_LSHIFT}, 'G');
        (void)journey.window(L"SnippingView", "the view for the area doesn't come");
        drag({area.left, area.top}, {area.right, area.bottom});
        bar = placeOf(journey.window(L"SnipRecordingBar", "the bar doesn't come"));
    }
    ~Recording() { stop(); }
    Recording(const Recording&) = delete;
    Recording& operator=(const Recording&) = delete;

    [[nodiscard]] static bool isOn() { return seenWindow(L"SnipRecordingBar") != nullptr; }
    static void stop() {
        if (isOn()) {
            tapWith({VK_LWIN, VK_LSHIFT}, 'G');
            waitUntil([] { return !isOn(); });
        }
    }

    Rect bar;
};

void leavesOutTheRecorder(const Journey& journey) {
    journey.saveInto(journey.saved);
    const Rect area{500, 300, 900, 560};
    const Recording recording(journey, area);
    glideTo({600, 400});
    glideTo({800, 500}, 1000);  // so that something moves in it
    const Rect& bar = recording.bar;
    const Rect around{std::min(area.left, bar.left) - 30, std::min(area.top, bar.top) - 30, std::max(area.right, bar.right) + 30,
                      std::max(area.bottom, bar.bottom) + 30};
    expect(seenWindow(L"SnipRecordingLine") != nullptr, "there is a line around the recorded area, and the bar beside it");
    const NextSnip over(journey);
    journey.take(around);
    expect(over.hasOnlyThePaper(L"the recording", around), "neither is in a snip over them");
    expect(Recording::isOn(), "and the recording goes on");
    Recording::stop();
    // Its card plays the GIF.
    const bool isSaved = waitUntil([&] {
        std::error_code none;
        const fs::directory_iterator files(journey.saved, none);
        return std::ranges::any_of(files, [](const auto& each) { return each.path().extension() == L".gif"; });
    }, 15000);
    expect(isSaved && waitUntil(isCardThere), "the GIF is saved, and its card is there");
    sleepFor(1000);
    const NextSnip corner(journey);
    takeQuickly(journey, cornerOfTheCard());
    expect(corner.hasOnlyThePaper(L"the card of a GIF", cornerOfTheCard()), "which isn't in the next snip either");
}

// ---- On another desktop of Windows ----

// A window of File Explorer stays on the first desktop, and so tells which one shows.
bool isOnTheFirst() { return seenWindow(L"CabinetWClass") != nullptr; }

// Another desktop, which is there and shows for as long as this lives.
class OtherDesktop {
public:
    OtherDesktop() {
        tapWith({VK_LWIN, VK_LCONTROL}, 'D');
        if (!waitUntil([] { return !isOnTheFirst(); }, 5000)) {
            throw Missing("Windows makes no other desktop");
        }
        sleepFor(1000);
    }
    ~OtherDesktop() {
        tapWith({VK_LWIN, VK_LCONTROL}, VK_F4);
        waitUntil(isOnTheFirst, 5000);
        sleepFor(1000);
    }
    OtherDesktop(const OtherDesktop&) = delete;
    OtherDesktop& operator=(const OtherDesktop&) = delete;
};

void usesAnotherDesktop(const Journey& journey) {
    const snip::SettingsStore store(L"Software\\Snipping");
    const Settings everywhere = store.load();
    Settings onlyHere = everywhere;
    onlyHere.pinOnEveryDesktop = false;
    ShellExecuteW(nullptr, L"open", journey.elsewhere.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    HWND const explorer = journey.window(L"CabinetWClass", "File Explorer doesn't open", 20000);
    sleepFor(1000);
    const Rect area{400, 350, 800, 600};
    journey.take(area);
    sleepFor(1000);
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    const Rect place = placeOf(journey.window(L"SnippingPin", "the pin doesn't come"));
    const auto isPinThere = [] { return seenWindow(L"SnippingPin") != nullptr; };
    {
        const OtherDesktop other;
        expect(isPinThere(), "a pin is on another desktop too");
        journey.take({900, 400, 1200, 600});
        expect(waitUntil([] { return seenWindow(L"SnippingPreview") != nullptr; }, 3000), "a snip can be taken there, and its preview comes");
        const Recording recording(journey, {900, 400, 1200, 600});
        expect(!isOnTheFirst(), "a GIF can be recorded there, and nothing goes back to the first desktop");
    }
    expect(isOnTheFirst() && isPinThere(), "back on the first one, the pin is still there");
    store.save(onlyHere, everywhere);
    sleepFor(1000);
    expect(isPinThere(), "set to stay on its desktop, it is still on this one");
    std::array<wchar_t, 100> title{};
    GetWindowTextW(seenWindow(L"SnippingPin"), title.data(), static_cast<int>(title.size()));
    const auto buttons = journey.reader.all(FindWindowW(L"Shell_TrayWnd", nullptr), UIA_ButtonControlTypeId, title.data());
    say("        the pin is called \"%ls\", and %zu buttons of the taskbar begin like that\n", title.data(), buttons.size());
    expect(title[0] != 0 && buttons.empty(), "without a place in the taskbar");
    {
        const OtherDesktop other;
        expect(!isPinThere() && !seenWindow(L"SnippingPinShadow"), "and not on another, nor does its shadow");
    }
    expect(isOnTheFirst() && isPinThere(), "and there again on the first one");
    store.save(everywhere, onlyHere);
    sleepFor(1000);
    glideTo({place.left + 30, place.top + 30});
    for (int i = 0; i < 2; ++i) {
        sendMouse(MOUSEEVENTF_LEFTDOWN);
        sendMouse(MOUSEEVENTF_LEFTUP);
        sleepFor(60);
    }
    PostMessageW(explorer, WM_CLOSE, 0, 0);
    sleepFor(1000);
}

// ---- Beside Windows' own tool ----

void timesBoth() {
    const snip::SettingsStore store(L"Software\\Snipping");
    const Settings ours = store.load();
    Settings windows = ours;
    windows.takeKeys.isOn = false;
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
            speeds[isOurs ? 0 : 1].push_back(timeOne(isOurs ? std::function<bool()>(isOurViewThere) : isWindowsThere, !isOurs));
        }
    }
    store.save(ours, windows);
    const Speed own = tellSpeed(say, "ours", speeds[0]);
    const Speed theirs = tellSpeed(say, "Windows'", speeds[1]);
    expect(own.dimmed > 0 && own.dimmed < theirs.dimmed, "ours is quicker than Windows' own");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    return play(argc, argv,
                {{"One snip", takesOne},
                 {"A quick series into a folder", savesASeries},
                 {"The whole screen, and nothing", takesAllOfIt},
                 {"What is there after Esc", letsGoAtOnce},
                 {"A pin", pinsOne},
                 {"A button of the card, let go beside it", letsGoBesideTheCard},
                 {"One menu, on the card and on a pin", usesTheMenu},
                 {"A finger on the card", tapsTheCard},
                 {"From the preview into File Explorer", dragsOutOfThePreview},
                 {"One of the recent snips", bringsOneBack},
                 {"The same area, and a color", pressesItsKeys},
                 drawing("Drawing", drawsOnOne),
                 drawing("From one window for drawing into the next", goesOnInTheNextWindow),
                 drawing("The clipboard while somebody draws", keepsTheClipboardUpToDate),
                 {"What is written on a snip", readsOne},
                 {"The pointer", takesThePointer},
                 {"The card and the next snip", leavesOutTheCard},
                 {"The toolbar and the next snip", leavesOutTheToolbar},
                 {"A recording and the next snip", leavesOutTheRecorder},
                 {"Another desktop", usesAnotherDesktop},
                 {"Beside Windows' own tool, in turns", [](const Journey&) { timesBoth(); }}},
                20);
}
