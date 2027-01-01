// The bar as real windows, which are made but never shown. The clicks are messages to the bar
// itself, so the mouse stays where it is.

#include "Check.h"
#include "capture/Screen.h"
#include "recorder/ForbiddenWindows.h"
#include "recorder/LineLayout.h"
#include "recorder/RecorderBar.h"
#include "win/Com.h"
#include "win/OutOfPictures.h"

#include <windows.h>
#include <ole2.h>
#include <uiautomation.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using snip::Point;
using snip::Rect;
using snip::Time;
using snip::recorder::BarButton;
using snip::recorder::BarLayout;
using snip::recorder::BarSide;
using snip::recorder::Hundredths;
using snip::recorder::RecorderBar;

namespace {

constexpr Rect Screen{0, 0, 1920, 1080};
constexpr Rect WorkArea{0, 0, 1920, 1040};

struct Click {
    BarButton button;
    Time pressed;
};

LPARAM asWindowsSays(Point place) { return MAKELPARAM(place.x, place.y); }

struct Desk {
    explicit Desk(const Rect& area = {500, 300, 900, 700})
        : bar(std::make_unique<RecorderBar>(
              RecorderBar::Place{.area = area, .screen = Screen, .workArea = WorkArea},
              RecorderBar::Options{.stopShortcut = L"Win+Shift+G"}, fonts, [this] { return facts; },
              RecorderBar::Actions{.press = [this](BarButton button, Time pressed) {
                  clicks.push_back({button, pressed});
                  if (goesOnClick) {
                      bar.reset();
                  }
              },
              .moveArea =
                  [this](const Rect& wanted, Point) {
                      const Rect there = snip::recorder::keptOn(Screen, wanted);
                      areas.push_back(there);
                      return RecorderBar::Place{.area = there, .screen = Screen, .workArea = WorkArea, .dpi = nextDpi};
                  },
              .moved = [this](const Rect& place) { places.push_back(place); },
              .usesPointer = [this](const Rect& where) { pointerAreas.push_back(where); }})) {
        bar->changeLook({});  // not as this PC is set
    }

    [[nodiscard]] Point middleOf(BarButton button) const {
        const auto& buttons = bar->layout().buttons;
        const auto found = std::ranges::find(buttons, button, &BarLayout::ButtonPlace::button);
        CHECK(found != buttons.end());
        const Rect place = found == buttons.end() ? Rect{} : found->place;
        return {place.left + place.width() / 2, place.top + place.height() / 2};
    }
    void click(BarButton down, BarButton up) const {
        const HWND window = bar->window();
        const LPARAM first = asWindowsSays(middleOf(down));
        const LPARAM second = asWindowsSays(middleOf(up));
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, first);
        SendMessageW(window, WM_LBUTTONUP, 0, second);
    }

    snip::ui::Fonts fonts;
    RecorderBar::Facts facts{.length = Hundredths{340}, .bytes = 13'926, .frames = 51, .framesPerSecond = 15};
    std::vector<Click> clicks;
    std::vector<Rect> places;        // where the bar has said that it is
    std::vector<Rect> pointerAreas;  // and where the pointer is its own
    std::vector<Rect> areas;         // where the recorded area has been dragged
    unsigned nextDpi = 96;           // of the screen where it is dragged
    bool goesOnClick = false;
    std::unique_ptr<RecorderBar> bar;
};

Rect placeOf(HWND window) {
    RECT place{};
    GetWindowRect(window, &place);
    return snip::capture::toRect(place);
}

// Where the bar goes beside that area, wherever there is room for it.
Rect besideArea(const Desk& desk, BarSide side, const Rect& area) {
    return snip::recorder::placeBar(side, area, desk.bar->layout().size, WorkArea, 96);
}

// Holds the bar at its left end, where there is no button, or by its arrows, or a side of the line.
struct Hand {
    explicit Hand(HWND bar) : window(bar) { press(); }
    explicit Hand(const Desk& desk) : window(desk.bar->window()), mouse(desk.middleOf(BarButton::MoveArea)) { press(); }
    // The bar listens to the pointer from then on.
    Hand(HWND line, HWND bar) : window(bar), mouse(inBar(line, bar)) {
        SendMessageW(line, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(1, 1));
    }
    static Point inBar(HWND line, HWND bar) {
        const Rect from = placeOf(line);
        const Rect to = placeOf(bar);
        return {from.left + 1 - to.left, from.top + 1 - to.top};
    }
    void press() const { SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, asWindowsSays(mouse)); }
    // From where it is now. Windows gives the place in the window, wherever that has gone.
    void moveBy(int right, int down) {
        const Rect before = placeOf(window);
        const Point at{mouse.x + right, mouse.y + down};
        SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(at.x, at.y));
        const Rect after = placeOf(window);
        mouse = {at.x + before.left - after.left, at.y + before.top - after.top};
    }
    void letGo() const { SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(mouse.x, mouse.y)); }

    HWND window;
    Point mouse{3, 5};  // in the bar
};

// Those of this thread. Walking through all windows on the desktop is not safe while other
// programs make some.
std::vector<HWND> windowsNamed(std::wstring_view name) {
    struct Search {
        std::wstring_view name;
        std::vector<HWND> found;
    } search{.name = name, .found = {}};
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND window, LPARAM parameter) -> BOOL {
            auto& all = *reinterpret_cast<Search*>(parameter);
            std::array<wchar_t, 64> itsName{};
            GetClassNameW(window, itsName.data(), static_cast<int>(itsName.size()));
            if (all.name == itsName.data()) {
                all.found.push_back(window);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

void staysOutOfTheWay() {
    const Desk desk;
    const auto line = windowsNamed(L"SnipRecordingLine");
    CHECK(line.size() == 4);
    std::vector<HWND> all = line;
    all.push_back(desk.bar->window());
    for (const HWND window : all) {
        const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        CHECK((style & WS_EX_NOACTIVATE) && (style & WS_EX_TOOLWINDOW) && (style & WS_EX_TOPMOST));
        CHECK(snip::isOutOfPictures(window));
        CHECK(!IsWindowVisible(window));
    }
    CHECK(std::ranges::all_of(all, [](HWND window) { return SendMessageW(window, WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE; }));
    const auto tooltips = windowsNamed(L"tooltips_class32");
    CHECK(tooltips.size() == 1 && snip::isOutOfPictures(tooltips.front()));
}

// Where the line should be around that area.
bool isLineAround(const Rect& area, unsigned dpi = 96) {
    const auto line = windowsNamed(L"SnipRecordingLine");
    const auto wanted = snip::recorder::layOutLine(area, Screen, dpi, {});
    return line.size() == wanted.size() && std::ranges::all_of(line, [&](HWND side) {
               return std::ranges::find(wanted, placeOf(side), &snip::recorder::LineSide::window) != wanted.end();
           });
}

void liesBesideTheArea() {
    const Desk desk;
    const Rect place = placeOf(desk.bar->window());
    CHECK(place.right == 900 && place.top == 708 && place.height() == 32 && place.width() == desk.bar->layout().size.width);
    CHECK(isLineAround({500, 300, 900, 700}));

    const Desk full(Screen);
    CHECK(windowsNamed(L"SnipRecordingLine").size() == 4);  // only those of the first one
    CHECK(placeOf(full.bar->window()).right == 1912 && placeOf(full.bar->window()).bottom == 1032);
    CHECK(desk.bar->layout().buttons.size() == 4 && full.bar->layout().buttons.size() == 3);  // it can't be moved
}

// So that nothing else of ours goes there.
void saysWhereItIs() {
    const auto placeNow = [](const Desk& desk) { return placeOf(desk.bar->window()); };
    const Desk desk;
    CHECK(!desk.places.empty() && desk.places.back() == placeNow(desk));
    const std::size_t before = desk.places.size();
    desk.bar->update();
    CHECK(desk.places.size() == before);  // only news
    desk.bar->changeLook({.textPercent = 200});
    CHECK(desk.places.size() == before + 1 && desk.places.back() == placeNow(desk));

    // Over a whole screen it goes after a moment, and comes back for a pause.
    Desk full(Screen);
    CHECK(full.places.back() == placeNow(full));
    Sleep(2100);
    full.bar->update();
    CHECK(full.places.back().empty());
    full.facts.paused = true;
    full.bar->update();
    CHECK(full.places.back() == placeNow(full));
}

// The area goes where the arrows are dragged, and the line and the bar go with it.
void movesTheArea() {
    Desk desk;
    const HWND window = desk.bar->window();
    const Rect start = placeOf(window);
    CHECK(desk.pointerAreas.back() == start);
    Hand hand(desk);
    CHECK(placeOf(window) == start && desk.pointerAreas.back() == Screen);  // a click alone moves nothing
    const std::size_t before = desk.places.size();
    hand.moveBy(0, 0);
    CHECK(placeOf(window) == start && desk.places.size() == before);
    const int tremble = GetSystemMetrics(SM_CXDRAG) - 1;  // still a click
    hand.moveBy(tremble, 0);
    CHECK(placeOf(window) == start && desk.areas.empty());
    hand.moveBy(-200 - tremble, 60);
    CHECK(desk.areas.back() == Rect(300, 360, 700, 760) && isLineAround(desk.areas.back()));
    CHECK(placeOf(window) == start.moved(-200, 60) && desk.places.back() == start.moved(-200, 60));
    hand.moveBy(10, -160);
    const Rect dropped = start.moved(-190, -100);
    CHECK(placeOf(window) == dropped && desk.places.back() == dropped);
    hand.letGo();
    CHECK(placeOf(window) == dropped && desk.pointerAreas.back() == dropped && desk.clicks.empty());
    const std::size_t moves = desk.areas.size();
    SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(90, 20));  // it was let go
    CHECK(placeOf(window) == dropped && desk.areas.size() == moves);

    // There it stays, whatever happens to the recording or to Windows.
    desk.facts.paused = true;
    desk.bar->update();
    desk.facts.paused = false;
    desk.bar->update();
    CHECK(placeOf(window) == dropped);
    desk.bar->changeLook({.textPercent = 200});
    CHECK(placeOf(window).right == dropped.right && placeOf(window).top == dropped.top && placeOf(window).height() > 32);
    desk.bar->changeLook({});
    CHECK(placeOf(window) == dropped && isLineAround(desk.areas.back()));

    // Another button is no handle.
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, asWindowsSays(desk.middleOf(BarButton::Stop)));
    SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-300, 200));
    SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(-300, 200));
    CHECK(placeOf(window) == dropped && desk.clicks.empty() && desk.areas.size() == moves);
}

// It stops at the edge of the screen, and goes on from there only once the pointer is back.
void keepsTheAreaOnTheScreen() {
    const Desk desk;
    const HWND window = desk.bar->window();
    Hand hand(desk);
    hand.moveBy(-600, 0);
    CHECK(desk.areas.back() == Rect(0, 300, 400, 700) && windowsNamed(L"SnipRecordingLine").size() == 3);
    CHECK(isLineAround(desk.areas.back()) && placeOf(window) == besideArea(desk, BarSide::Below, desk.areas.back()));
    hand.moveBy(100, 0);
    CHECK(desk.areas.back().left == 0);
    hand.moveBy(20, 0);
    CHECK(desk.areas.back() == Rect(20, 300, 420, 700) && isLineAround(desk.areas.back()));
    CHECK(windowsNamed(L"SnipRecordingLine").size() == 4 && placeOf(window) == besideArea(desk, BarSide::Below, desk.areas.back()));

    // The bar is below as long as somebody holds it, although it lies over the area there.
    hand.moveBy(0, 2000);
    CHECK(desk.areas.back() == Rect(20, 680, 420, 1080) && placeOf(window).bottom == WorkArea.bottom);
    hand.letGo();
    CHECK(placeOf(window) == besideArea(desk, BarSide::Above, desk.areas.back()) && placeOf(window).bottom == 672);
    CHECK(desk.pointerAreas.back() == placeOf(window));
}

void canBeHeldByTheLine() {
    Desk desk;
    const HWND window = desk.bar->window();
    const Rect start = placeOf(window);
    const auto line = windowsNamed(L"SnipRecordingLine");
    // The pointer turns into a cross there, which doesn't belong into the recording either.
    SendMessageW(line.front(), WM_MOUSEMOVE, 0, MAKELPARAM(1, 1));
    CHECK(desk.pointerAreas.back() == Screen);
    SendMessageW(line.front(), WM_MOUSELEAVE, 0, 0);
    CHECK(desk.pointerAreas.back() == start);
    for (const HWND side : line) {
        Hand hand(side, window);
        hand.moveBy(30, 20);
        hand.letGo();
    }
    CHECK(desk.areas.back() == Rect(620, 380, 1020, 780) && placeOf(window) == start.moved(120, 80));
    CHECK(isLineAround(desk.areas.back()) && desk.pointerAreas.back() == placeOf(window) && desk.clicks.empty());
}

// Another screen can have another scaling.
void goesToAnotherScaling() {
    Desk desk;
    const HWND window = desk.bar->window();
    const Rect start = placeOf(window);
    Hand hand(desk);
    desk.nextDpi = 192;
    hand.moveBy(100, -100);
    const Rect large = placeOf(window);
    CHECK(isLineAround({600, 200, 1000, 600}, 192) && large.right == 1000 && large.top == 616 && large.height() == 64);
    desk.nextDpi = 96;
    hand.moveBy(-100, 100);
    hand.letGo();
    CHECK(isLineAround({500, 300, 900, 700}) && placeOf(window) == start);
}

// With no room beside the area it lies in it.
constexpr Rect High{500, 20, 1500, 1060};

// Dragged by anything but its buttons it goes by itself, whether it was beside the area or in it, and stays there.
void goesByItself() {
    for (const Rect& area : {Rect{500, 300, 900, 700}, High}) {
        Desk desk(area);
        const HWND window = desk.bar->window();
        const Rect start = placeOf(window);
        CHECK(area != High || (start.right == 1492 && start.bottom == 1032));
        Hand hand(window);
        hand.moveBy(200, -400);
        hand.letGo();
        const Rect dropped = start.moved(200, -400);
        CHECK(placeOf(window) == dropped && desk.areas.empty() && isLineAround(area));
        desk.bar->changeLook({.textPercent = 200});
        CHECK(placeOf(window).right == dropped.right && placeOf(window).top == dropped.top && placeOf(window).height() > 32);
        desk.bar->changeLook({});
        CHECK(placeOf(window) == dropped);

        // When the area goes, by its line or by the arrows, it goes with it.
        Hand onLine(windowsNamed(L"SnipRecordingLine").front(), window);
        onLine.moveBy(-60, 0);
        onLine.letGo();
        CHECK(desk.areas.back() == area.moved(-60, 0) && placeOf(window) == dropped.moved(-60, 0));
        Hand onArrows(desk);
        onArrows.moveBy(20, 0);
        onArrows.letGo();
        CHECK(desk.areas.back() == area.moved(-40, 0) && placeOf(window) == dropped.moved(-40, 0));
    }
}

// Where the screen ends, the area goes on without it. From there it goes with the area again, not only once that is back.
void goesOnFromWhereTheScreenEnds() {
    const Desk desk;
    const HWND window = desk.bar->window();
    Hand hand(window);
    hand.moveBy(900, -600);
    hand.letGo();
    const Rect dropped = placeOf(window);
    Hand there(desk);
    there.moveBy(500, 0);
    there.letGo();
    const Rect atTheEnd = placeOf(window);
    CHECK(desk.areas.back().left == 1000 && atTheEnd == Rect(1920 - dropped.width(), dropped.top, 1920, dropped.bottom));
    Hand back(desk);
    back.moveBy(-50, 0);
    back.letGo();
    CHECK(desk.areas.back().left == 950 && placeOf(window) == atTheEnd.moved(-50, 0));
}

void staysWholeWhileItIsDragged() {
    const Desk desk(High);
    const HWND window = desk.bar->window();
    const auto size = desk.bar->layout().size;
    Hand hand(window);
    hand.moveBy(-5000, 5000);
    CHECK(placeOf(window) == Rect(0, WorkArea.bottom - size.height, size.width, WorkArea.bottom));  // not over the taskbar
    hand.moveBy(5050, -5000 - WorkArea.bottom);
    CHECK(placeOf(window).top == 0 && placeOf(window).left >= 0);
    hand.moveBy(9000, 0);
    CHECK(placeOf(window) == Rect(1920 - size.width, 0, 1920, size.height));
    hand.letGo();
    CHECK(desk.pointerAreas.back() == placeOf(window));
}

// Over a whole screen it goes after a moment, and comes back where it was put.
void isWhereItWasPutAfterAPause() {
    Desk full(Screen);
    const HWND window = full.bar->window();
    Hand hand(window);
    hand.moveBy(-700, -500);
    const Rect dropped = placeOf(window);
    Sleep(2100);
    full.bar->update();
    CHECK(full.places.back() == dropped);  // not while somebody holds it
    hand.moveBy(3000, 0);                  // the mouse is beyond the end of the screen, and the bar isn't
    hand.moveBy(-3000, 0);
    CHECK(placeOf(window) == dropped);
    hand.letGo();
    SendMessageW(window, WM_MOUSELEAVE, 0, 0);
    Sleep(2100);
    full.bar->update();
    CHECK(full.places.back().empty() && full.pointerAreas.back().empty());
    full.facts.paused = true;
    full.bar->update();
    CHECK(full.places.back() == dropped);
}

void followsTheScaling() {
    const Desk desk;
    const HWND window = desk.bar->window();
    const Rect before = placeOf(window);
    const RECT suggested{0, 0, 10, 10};
    SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(192, 192), reinterpret_cast<LPARAM>(&suggested));
    const Rect large = placeOf(window);
    CHECK(isLineAround({500, 300, 900, 700}, 192) && large.right == 900 && large.top == 716 && large.height() == 64);
    SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(96, 96), reinterpret_cast<LPARAM>(&suggested));
    CHECK(placeOf(window) == before);
}

void tellsWhichButton() {
    Desk desk;
    const LPARAM stop = asWindowsSays(desk.middleOf(BarButton::Stop));
    for (const BarButton button : {BarButton::PauseOrResume, BarButton::Stop, BarButton::Cancel}) {
        const std::size_t before = desk.clicks.size();
        desk.click(button, button);
        CHECK(desk.clicks.size() == before + 1 && desk.clicks.back().button == button);
    }
    CHECK(snip::now() - desk.clicks.back().pressed < 5s);
    desk.click(BarButton::PauseOrResume, BarButton::Stop);  // let go of somewhere else
    desk.click(BarButton::MoveArea, BarButton::MoveArea);   // which is there to be dragged
    SendMessageW(desk.bar->window(), WM_LBUTTONUP, 0, stop);  // pressed elsewhere
    SendMessageW(desk.bar->window(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(3, 3));
    SendMessageW(desk.bar->window(), WM_LBUTTONUP, 0, stop);
    CHECK(desk.clicks.size() == 3);

    // Windows sometimes says in the middle of a press that the pointer has gone.
    SendMessageW(desk.bar->window(), WM_LBUTTONDOWN, MK_LBUTTON, stop);
    SendMessageW(desk.bar->window(), WM_MOUSELEAVE, 0, 0);
    SendMessageW(desk.bar->window(), WM_LBUTTONUP, 0, stop);
    CHECK(desk.clicks.size() == 4 && desk.clicks.back().button == BarButton::Stop);
}

void canGoInAClick() {
    Desk desk;
    desk.goesOnClick = true;
    desk.click(BarButton::Stop, BarButton::Stop);
    CHECK(!desk.bar && desk.clicks.size() == 1);
    CHECK(windowsNamed(L"SnipRecordingBar").empty() && windowsNamed(L"SnipRecordingLine").empty());
}

void followsTheRecording() {
    Desk desk;
    const auto words = [&](std::size_t fact) { return desk.bar->layout().facts.at(fact).words; };
    CHECK(desk.bar->layout().timeWords == L"0:03" && words(0).starts_with(L"13") && words(1) == L"15 fps");
    desk.facts = {.length = Hundredths{6100}, .bytes = 5'000'000, .frames = 900, .paused = true};
    desk.bar->update();
    CHECK(desk.bar->layout().timeWords == L"1:01" && words(1) == L"Paused");
    desk.bar->changeLook({.textPercent = 200});
    CHECK(desk.bar->layout().size.height > 32 && windowsNamed(L"SnipRecordingLine").size() == 4);
    // Windows says that something changed, so the bar looks how this PC is set.
    SendMessageW(desk.bar->window(), WM_THEMECHANGED, 0, 0);
    CHECK(desk.bar->layout().size.height == 32 || snip::readWindowsLook().textPercent > 100);
}

void drawsItself() {
    const Desk desk;
    const HWND window = desk.bar->window();
    InvalidateRect(window, nullptr, FALSE);
    SendMessageW(window, WM_PAINT, 0, 0);  // must not throw, though nothing can be seen
    CHECK(IsWindow(window) != FALSE);
}

std::wstring take(BSTR words) {
    std::wstring result(words ? words : L"");
    SysFreeString(words);
    return result;
}

struct Heard {
    std::wstring name;
    std::wstring value;
    CONTROLTYPEID type = 0;
};

// Asks as Narrator does: from another thread, through Windows. The bar has to answer meanwhile.
template <typename Ask>
void askElsewhere(Ask ask) {
    std::atomic<bool> done = false;
    std::jthread asking([&] {
        CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
        {
            snip::ComPtr<IUIAutomation> automation;
            CHECK(SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))));
            if (automation) {
                ask(*automation.Get());
            }
        }
        CoUninitialize();
        done = true;
    });
    const auto handleMessages = [] {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    };
    while (!done) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
        handleMessages();
    }
    handleMessages();
}

std::vector<Heard> hear(HWND window, int press = -1) {
    std::vector<Heard> heard;
    askElsewhere([&](IUIAutomation& automation) {
        snip::ComPtr<IUIAutomationElement> bar;
        snip::ComPtr<IUIAutomationTreeWalker> walker;
        CHECK(SUCCEEDED(automation.ElementFromHandle(window, &bar)));
        CHECK(SUCCEEDED(automation.get_RawViewWalker(&walker)));
        const auto add = [&](IUIAutomationElement& element) {
            Heard& item = heard.emplace_back();
            BSTR name = nullptr;
            element.get_CurrentName(&name);
            item.name = take(name);
            element.get_CurrentControlType(&item.type);
            snip::ComPtr<IUIAutomationValuePattern> value;
            if (SUCCEEDED(element.GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value))) && value) {
                BSTR words = nullptr;
                value->get_CurrentValue(&words);
                item.value = take(words);
            }
        };
        if (!bar || !walker) {
            return;
        }
        add(*bar.Get());
        snip::ComPtr<IUIAutomationElement> child;
        walker->GetFirstChildElement(bar.Get(), &child);
        for (int i = 0; child; ++i) {
            add(*child.Get());
            if (i == press) {
                snip::ComPtr<IUIAutomationInvokePattern> button;
                child->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&button));
                CHECK(button && SUCCEEDED(button->Invoke()));
            }
            snip::ComPtr<IUIAutomationElement> next;
            walker->GetNextSiblingElement(child.Get(), &next);
            child = next;
        }
    });
    return heard;
}

void speaksToNarrator() {
    Desk desk;
    constexpr int Stop = 6;  // after the time, three numbers, the arrows and Pause
    const auto recording = hear(desk.bar->window(), Stop);
    CHECK(recording.size() == 9);
    if (recording.size() == 9) {
        CHECK(recording[0].name == L"Recording controls" && recording[0].type == UIA_ToolBarControlTypeId);
        CHECK(recording[1].name == L"Recording time" && recording[1].value == L"0:03");
        CHECK(recording[2].name == L"GIF size so far" && !recording[2].value.empty());
        CHECK(recording[3].name == L"Frames in the last second" && recording[3].value == L"15 fps");
        CHECK(recording[4].name == L"Frames so far" && recording[4].value == L"51 frames");
        CHECK(recording[5].name == L"Drag to move the area" && recording[5].type == UIA_TextControlTypeId);
        CHECK(recording[6].name == L"Pause recording" && recording[6].type == UIA_ButtonControlTypeId);
        CHECK(recording[7].name == L"Stop recording" && recording[8].name == L"Cancel recording");
    }
    CHECK(desk.clicks.size() == 1 && desk.clicks.front().button == BarButton::Stop);

    desk.facts.paused = true;
    desk.bar->update();
    const auto paused = hear(desk.bar->window());
    CHECK(paused.size() == 9 && paused[3].name == L"Recording paused" && paused[3].value.empty());
    CHECK(paused.size() == 9 && paused[6].name == L"Resume recording");
}

// Narrator may still hold on to a bar that is gone.
void leavesNarratorBehind() {
    Desk desk;
    desk.goesOnClick = true;
    const auto stop = static_cast<int>(desk.bar->layout().facts.size()) + 3;
    const auto heard = hear(desk.bar->window(), stop);  // goes on asking after it has pressed Stop
    CHECK(heard.size() >= static_cast<std::size_t>(stop) + 2);
    CHECK(!desk.bar && desk.clicks.size() == 1);
}

// Narrator can ask at any moment, also while the bar is being made and while it goes.
void standsQuestionsAtAnyMoment() {
    std::atomic<HWND> window = nullptr;
    const std::jthread asking([&](const std::stop_token& stop) {
        while (!stop.stop_requested()) {
            DWORD_PTR answer = 0;
            SendMessageTimeoutW(window, WM_GETOBJECT, 0, UiaRootObjectId, SMTO_NORMAL, 50, &answer);
        }
    });
    for (int i = 0; i < 100; ++i) {
        const Desk desk;
        window = desk.bar->window();
        desk.bar->update();
    }
    window = nullptr;
}

// Whatever is on the desktop now, the question has an answer. Areas off every screen have none.
void asksAboutForbiddenWindows() {
    const auto start = snip::now();
    (void)snip::recorder::hasForbiddenWindow(Screen);
    CHECK(snip::now() - start < 1s);
    CHECK(!snip::recorder::hasForbiddenWindow({-32000, -20000, -31000, -19000}));
}

}  // namespace

int main() {
    staysOutOfTheWay();
    liesBesideTheArea();
    saysWhereItIs();
    movesTheArea();
    keepsTheAreaOnTheScreen();
    canBeHeldByTheLine();
    goesToAnotherScaling();
    goesByItself();
    goesOnFromWhereTheScreenEnds();
    staysWholeWhileItIsDragged();
    isWhereItWasPutAfterAPause();
    followsTheScaling();
    tellsWhichButton();
    canGoInAClick();
    followsTheRecording();
    drawsItself();
    speaksToNarrator();
    leavesNarratorBehind();
    standsQuestionsAtAnyMoment();
    asksAboutForbiddenWindows();
    return checkResult();
}
