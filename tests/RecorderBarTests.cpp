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
using snip::recorder::Hundredths;
using snip::recorder::RecorderBar;

namespace {

constexpr Rect Screen{0, 0, 1920, 1080};
constexpr Rect WorkArea{0, 0, 1920, 1040};

struct Click {
    BarButton button;
    Time pressed;
};

struct Desk {
    explicit Desk(const Rect& area = {500, 300, 900, 700})
        : bar(std::make_unique<RecorderBar>(
              RecorderBar::Place{.area = area, .screen = Screen, .workArea = WorkArea}, L"Win+Shift+G", fonts,
              [this] { return facts; },
              RecorderBar::Actions{.press = [this](BarButton button, Time pressed) {
                  clicks.push_back({button, pressed});
                  if (goesOnClick) {
                      bar.reset();
                  }
              },
              .moved = [this](const Rect& place) { places.push_back(place); },
              .usesPointer = [this](const Rect& where) { pointerAreas.push_back(where); }})) {
        bar->changeLook({});  // not as this PC is set
    }

    [[nodiscard]] LPARAM middleOf(std::size_t button) const {
        const Rect& place = bar->layout().buttons[button].place;
        return MAKELPARAM(place.left + place.width() / 2, place.top + place.height() / 2);
    }
    void click(std::size_t down, std::size_t up) const {
        const HWND window = bar->window();
        const LPARAM first = middleOf(down);
        const LPARAM second = middleOf(up);
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, first);
        SendMessageW(window, WM_LBUTTONUP, 0, second);
    }

    snip::ui::Fonts fonts;
    RecorderBar::Facts facts{.length = Hundredths{340}, .bytes = 13'926};
    std::vector<Click> clicks;
    std::vector<Rect> places;        // where the bar has said that it is
    std::vector<Rect> pointerAreas;  // and where the pointer is its own
    bool goesOnClick = false;
    std::unique_ptr<RecorderBar> bar;
};

Rect placeOf(HWND window) {
    RECT place{};
    GetWindowRect(window, &place);
    return snip::capture::toRect(place);
}

// Holds the bar at its left end, where there is no button.
struct Hand {
    explicit Hand(HWND bar) : window(bar) { SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(3, 5)); }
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
    for (const HWND window : line) {
        CHECK((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0);
    }
    CHECK(SendMessageW(desk.bar->window(), WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE);
    const auto tooltips = windowsNamed(L"tooltips_class32");
    CHECK(tooltips.size() == 1 && snip::isOutOfPictures(tooltips.front()));
}

void standsBelowTheArea() {
    const Desk desk;
    RECT place{};
    GetWindowRect(desk.bar->window(), &place);
    CHECK(place.right == 900 && place.top == 708);
    CHECK(place.right - place.left == desk.bar->layout().size.width && place.bottom - place.top == 40);

    const Desk full(Screen);
    CHECK(windowsNamed(L"SnipRecordingLine").size() == 4);  // only those of the first one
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

void canBeDragged() {
    Desk desk;
    const HWND window = desk.bar->window();
    const Rect start = placeOf(window);
    CHECK(desk.pointerAreas.back() == start);
    Hand hand(window);
    CHECK(placeOf(window) == start && desk.pointerAreas.back() == Screen);  // a click alone moves nothing
    hand.moveBy(-200, 60);
    CHECK(placeOf(window) == start.moved(-200, 60) && desk.places.back() == start.moved(-200, 60));
    hand.moveBy(10, -400);
    const Rect dropped = start.moved(-190, -340);
    CHECK(placeOf(window) == dropped && desk.places.back() == dropped);
    hand.letGo();
    CHECK(placeOf(window) == dropped && desk.pointerAreas.back() == dropped && desk.clicks.empty());
    SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(90, 20));  // it was let go
    CHECK(placeOf(window) == dropped);

    // There it stays, whatever happens to the recording or to Windows.
    desk.facts.paused = true;
    desk.bar->update();
    desk.facts.paused = false;
    desk.bar->update();
    CHECK(placeOf(window) == dropped);
    desk.bar->changeLook({.textPercent = 200});
    CHECK(placeOf(window).right == dropped.right && placeOf(window).top == dropped.top && placeOf(window).height() > 40);
    desk.bar->changeLook({});
    CHECK(placeOf(window) == dropped);

    // A button is no handle.
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, desk.middleOf(1));
    SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-300, 200));
    SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(-300, 200));
    CHECK(placeOf(window) == dropped && desk.clicks.empty());
}

void staysWholeWhileItIsDragged() {
    const Desk desk;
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
    CHECK(placeOf(window).height() == 80 && placeOf(window).right == before.right && placeOf(window).top == 716);
    const auto line = windowsNamed(L"SnipRecordingLine");
    const auto wanted = snip::recorder::layOutLine({500, 300, 900, 700}, Screen, 192, {});
    CHECK(line.size() == 4 && wanted.size() == 4);
    for (const HWND side : line) {
        CHECK(std::ranges::find(wanted, placeOf(side), &snip::recorder::LineSide::window) != wanted.end());
    }
    SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(96, 96), reinterpret_cast<LPARAM>(&suggested));
    CHECK(placeOf(window) == before);
}

void tellsWhichButton() {
    Desk desk;
    for (std::size_t i = 0; i < 3; ++i) {
        desk.click(i, i);
        CHECK(desk.clicks.size() == i + 1 && desk.clicks.back().button == static_cast<BarButton>(i));
    }
    CHECK(snip::now() - desk.clicks.back().pressed < 5s);
    desk.click(0, 1);  // let go of somewhere else
    SendMessageW(desk.bar->window(), WM_LBUTTONUP, 0, desk.middleOf(1));  // pressed elsewhere
    SendMessageW(desk.bar->window(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(3, 3));
    SendMessageW(desk.bar->window(), WM_LBUTTONUP, 0, desk.middleOf(1));
    CHECK(desk.clicks.size() == 3);
}

void canGoInAClick() {
    Desk desk;
    desk.goesOnClick = true;
    desk.click(1, 1);
    CHECK(!desk.bar && desk.clicks.size() == 1);
    CHECK(windowsNamed(L"SnipRecordingBar").empty() && windowsNamed(L"SnipRecordingLine").empty());
}

void followsTheRecording() {
    Desk desk;
    CHECK(desk.bar->layout().timeWords == L"0:03" && desk.bar->layout().detailWords.starts_with(L"13"));
    desk.facts = {.length = Hundredths{6100}, .bytes = 5'000'000, .paused = true};
    desk.bar->update();
    CHECK(desk.bar->layout().timeWords == L"1:01" && desk.bar->layout().detailWords == L"Paused");
    desk.bar->changeLook({.textPercent = 200});
    CHECK(desk.bar->layout().size.height > 40 && windowsNamed(L"SnipRecordingLine").size() == 4);
    // Windows says that something changed, so the bar looks how this PC is set.
    SendMessageW(desk.bar->window(), WM_THEMECHANGED, 0, 0);
    CHECK((desk.bar->layout().size.height == 40) == (snip::readWindowsLook().textPercent < 125));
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
    const auto recording = hear(desk.bar->window(), 3);
    CHECK(recording.size() == 6);
    if (recording.size() == 6) {
        CHECK(recording[0].name == L"Recording controls" && recording[0].type == UIA_ToolBarControlTypeId);
        CHECK(recording[1].name == L"Recording time" && recording[1].value == L"0:03");
        CHECK(recording[2].name == L"GIF size so far" && !recording[2].value.empty());
        CHECK(recording[3].name == L"Pause recording" && recording[3].type == UIA_ButtonControlTypeId);
        CHECK(recording[4].name == L"Stop recording" && recording[5].name == L"Cancel recording");
    }
    CHECK(desk.clicks.size() == 1 && desk.clicks.front().button == BarButton::Stop);

    desk.facts.paused = true;
    desk.bar->update();
    const auto paused = hear(desk.bar->window());
    CHECK(paused.size() == 6 && paused[2].name == L"Recording paused" && paused[2].value.empty());
    CHECK(paused.size() == 6 && paused[3].name == L"Resume recording");
}

// Narrator may still hold on to a bar that is gone.
void leavesNarratorBehind() {
    Desk desk;
    desk.goesOnClick = true;
    const auto heard = hear(desk.bar->window(), 3);  // goes on asking after it has pressed Stop
    CHECK(heard.size() >= 5);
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
    standsBelowTheArea();
    saysWhereItIs();
    canBeDragged();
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
