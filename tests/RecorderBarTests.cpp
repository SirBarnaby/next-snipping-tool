// The bar as real windows, which are made but never shown. The clicks are messages to the bar
// itself, so the mouse stays where it is.

#include "Check.h"
#include "recorder/ForbiddenWindows.h"
#include "recorder/RecorderBar.h"
#include "win/OutOfPictures.h"

#include <windows.h>
#include <objbase.h>

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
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
              }})) {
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
    bool goesOnClick = false;
    std::unique_ptr<RecorderBar> bar;
};

std::vector<HWND> windowsNamed(const wchar_t* name) {
    std::vector<HWND> found;
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, name, nullptr)) != nullptr;) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) {
            found.push_back(window);
        }
    }
    return found;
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
    tellsWhichButton();
    canGoInAClick();
    followsTheRecording();
    drawsItself();
    asksAboutForbiddenWindows();
    return checkResult();
}
