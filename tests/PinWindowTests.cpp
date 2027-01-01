// A real pin that never reaches the screen. The mouse and the keys are messages to it alone.

#include "Check.h"
#include "Printed.h"
#include "ui/PinWindow.h"
#include "ui/Sample.h"
#include "win/OutOfPictures.h"

#include <objbase.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::ui;
using test::pixelOf;

namespace {

constexpr Rect Snipped{300, 200, 500, 300};

std::shared_ptr<const Image> plain(std::uint32_t color, std::uint32_t width = 200, std::uint32_t height = 100) {
    Image image(width, height);
    std::fill_n(reinterpret_cast<std::uint32_t*>(image.pixels().data()), std::size_t{width} * height, color);
    return std::make_shared<const Image>(std::move(image));
}

Image drawPin(const Image& picture, Size size, int edge, look::Color accent, Fonts& fonts) {
    return drawImage({size.width + 2 * edge, size.height + 2 * edge}, fonts, [&](const Canvas& canvas, ID2D1RenderTarget& target) {
        paintPin(canvas, target, toBitmap(target, multipliedByAlpha(picture)).Get(), size, edge, accent);
    });
}

struct Tested {
    explicit Tested(std::shared_ptr<const Image> picture = plain(0xFF336699), bool plays = false)
        : pin(painter, {.closed = [this] { heard.emplace_back(L"closed"); },
               .menuWanted = [this](POINT at) { heard.push_back(L"menu " + std::to_wstring(at.x) + L" " + std::to_wstring(at.y)); },
               .keyWithCtrl =
                   [this](std::uint8_t key, bool) {
                       heard.push_back(std::wstring(L"Ctrl+") + static_cast<wchar_t>(key));
                       return true;
                   },
               .clicked = [this] { heard.emplace_back(L"click"); }},
              std::move(picture), Snipped, readWindowsLook(), {.name = L"Screenshot 1", .plays = plays, .unseen = true}) {}

    void send(UINT message, WPARAM wide, int x = 0, int y = 0) { SendMessageW(pin.window(), message, wide, MAKELPARAM(x, y)); }
    [[nodiscard]] Rect window() const {
        RECT area{};
        GetWindowRect(pin.window(), &area);
        return {area.left, area.top, area.right, area.bottom};
    }
    static WPARAM wheel(int delta, bool ctrl = false) { return MAKEWPARAM(ctrl ? MK_CONTROL : 0, delta); }

    inline static PinPainter painter;  // shared, as in the app
    std::vector<std::wstring> heard;
    PinWindow pin;
};

void coversExactlyWhatWasSnipped() {
    Tested tested;
    const int edge = look::scaled(1, GetDpiForWindow(tested.pin.window()));
    CHECK((tested.window() == Rect{300 - edge, 200 - edge, 500 + edge, 300 + edge}));
    const auto style = GetWindowLongPtrW(tested.pin.window(), GWL_EXSTYLE);
    CHECK((style & WS_EX_TOPMOST) != 0 && (style & WS_EX_TOOLWINDOW) != 0 && (style & WS_EX_APPWINDOW) == 0);
    CHECK(!isOutOfPictures(tested.pin.window()));  // it is part of what people see
    CHECK(GetForegroundWindow() != tested.pin.window());
    tested.pin.setOnEveryDesktop(false);
    CHECK((GetWindowLongPtrW(tested.pin.window(), GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0 && IsWindowVisible(tested.pin.window()));
    HWND const owner = GetWindow(tested.pin.window(), GW_OWNER);
    CHECK(owner && !IsWindowVisible(owner));  // so it has no place in the taskbar
    CHECK((GetWindowLongPtrW(owner, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0);  // or Windows would show the pin on every desktop
}

void movesZoomsAndFades() {
    Tested tested;
    tested.send(WM_LBUTTONDOWN, MK_LBUTTON, 20, 20);
    tested.send(WM_MOUSEMOVE, MK_LBUTTON, 120, 70);
    CHECK((tested.pin.shape().area() == Rect{400, 250, 600, 350}));
    tested.send(WM_LBUTTONUP, 0, 20, 20);
    tested.send(WM_MOUSEMOVE, 0, 60, 60);  // no longer held
    CHECK((tested.pin.shape().area() == Rect{400, 250, 600, 350}) && tested.heard.empty());

    // A hand that isn't quite still, and the space bar
    tested.send(WM_LBUTTONDOWN, MK_LBUTTON, 20, 20);
    tested.send(WM_MOUSEMOVE, MK_LBUTTON, 21, 19);
    tested.send(WM_LBUTTONUP, 0, 21, 19);
    tested.send(WM_KEYDOWN, VK_SPACE);
    CHECK((tested.pin.shape().area() == Rect{400, 250, 600, 350}));
    CHECK((tested.heard == std::vector<std::wstring>{L"click", L"click"}));
    tested.heard.clear();

    tested.send(WM_MOUSEWHEEL, Tested::wheel(WHEEL_DELTA), 400, 250);  // on the desktop, as Windows sends it
    CHECK((tested.pin.shape().area() == Rect{400, 250, 620, 360}));
    for (int i = 0; i < 4; ++i) {  // a touchpad
        tested.send(WM_MOUSEWHEEL, Tested::wheel(-WHEEL_DELTA / 4), 400, 250);
    }
    CHECK((tested.pin.shape().area() == Rect{400, 250, 600, 350}));
    tested.send(WM_MOUSEWHEEL, Tested::wheel(-2 * WHEEL_DELTA, true), 400, 250);
    CHECK(tested.pin.shape().opacity() == 80 && tested.pin.shape().isRealSize());

    // A step that waits for more turns of the wheel, and only a part of a step comes.
    PostMessageW(tested.pin.window(), WM_MOUSEWHEEL, Tested::wheel(WHEEL_DELTA / 4), MAKELPARAM(400, 250));
    const int before = tested.window().width();
    tested.send(WM_MOUSEWHEEL, Tested::wheel(WHEEL_DELTA), 400, 250);
    CHECK(tested.window().width() == before);
    MSG last;
    while (PeekMessageW(&last, tested.pin.window(), WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE)) {
        DispatchMessageW(&last);
    }
    CHECK(tested.window().width() == before + 20);
    tested.send(WM_MOUSEWHEEL, Tested::wheel(-WHEEL_DELTA / 4), 400, 250);
    tested.send(WM_MOUSEWHEEL, Tested::wheel(-WHEEL_DELTA), 400, 250);
    CHECK(tested.pin.shape().isRealSize());

    tested.send(WM_KEYDOWN, VK_RIGHT);
    tested.send(WM_KEYDOWN, VK_DOWN);
    CHECK((tested.pin.shape().area() == Rect{401, 251, 601, 351}) && tested.window().left < 401);
    tested.send(WM_KEYDOWN, VK_ADD);
    CHECK(!tested.pin.shape().isRealSize());
    tested.pin.toRealSize();
    CHECK(tested.pin.shape().isRealSize());
    const Rect place = tested.pin.shape().area();
    tested.pin.bringForward();
    CHECK(tested.pin.shape().area() == place && tested.pin.shape().opacity() == 100);

    CHECK(tested.heard.empty());
    tested.send(WM_CONTEXTMENU, 0, 410, 260);
    SendMessageW(tested.pin.window(), WM_CONTEXTMENU, 0, -1);  // from the keyboard
    tested.send(WM_LBUTTONDBLCLK, MK_LBUTTON, 20, 20);
    tested.send(WM_KEYDOWN, VK_ESCAPE);
    const std::wstring middle = L"menu " + std::to_wstring((place.left + place.right) / 2) + L" " +
                                std::to_wstring((place.top + place.bottom) / 2);
    CHECK((tested.heard == std::vector<std::wstring>{L"menu 410 260", middle, L"closed", L"closed"}));
}

void looksLikeTheSnip() {
    Fonts fonts;
    const look::Color accent = look::rgb(0x0078D7);
    const Image drawn = drawPin(*plain(0xFF336699), {200, 100}, 2, accent, fonts);
    CHECK(drawn.width() == 204 && drawn.height() == 104);
    CHECK(pixelOf(drawn, 100, 50) == 0xFF336699 && pixelOf(drawn, 2, 2) == 0xFF336699 && pixelOf(drawn, 201, 101) == 0xFF336699);
    CHECK(pixelOf(drawn, 1, 50) == 0xFF0078D7 && pixelOf(drawn, 0, 50) == 0xFF0078D7 && pixelOf(drawn, 203, 103) == 0xFF0078D7);
    CHECK(pixelOf(drawPin(*plain(0xFF336699), {100, 50}, 0, accent, fonts), 50, 25) == 0xFF336699);

    // A freeform one has no line around it, and what is outside can be seen through.
    Tested freeform(plain(0x00000000));
    CHECK(freeform.window() == Snipped);
    CHECK(pixelOf(drawPin(*plain(0x80FF0000), {200, 100}, 0, accent, fonts), 50, 25) == 0x80800000);

    freeform.pin.setPicture(plain(0xFF00FF00, 80, 60));  // cropped in the window for drawing
    CHECK((freeform.pin.shape().area() == Rect{300, 200, 380, 260}));

    // Mostly over the edge of the screen, and then cropped. Some of it still shows.
    Tested atEdge;
    atEdge.send(WM_LBUTTONDOWN, MK_LBUTTON, 20, 20);
    atEdge.send(WM_MOUSEMOVE, MK_LBUTTON, 20 - 300 - 170, 20);
    atEdge.send(WM_LBUTTONUP, 0, 20, 20);
    const int before = atEdge.pin.shape().area().right;
    atEdge.pin.setPicture(plain(0xFF00FF00, 60, 60));
    CHECK(before > 0 && atEdge.pin.shape().area().right > 0);
}

void changesWhatIsAroundIt() {
    Tested tested;
    const auto edge = [&] { return tested.pin.shape().area().left - tested.window().left; };
    const int line = look::scaled(1, GetDpiForWindow(tested.pin.window()));
    CHECK(edge() == line);
    tested.pin.setFrame({.border = 3});
    CHECK(edge() == look::scaled(3, GetDpiForWindow(tested.pin.window())) && (tested.pin.shape().area() == Snipped));  // it grows outward only
    tested.pin.setFrame({.border = 0});
    CHECK(tested.window() == Snipped);

    // The shadow lies right below it and goes with it, and clicks go through.
    HWND const shadow = tested.pin.shadow();
    const auto place = [](HWND window) {
        RECT area{};
        GetWindowRect(window, &area);
        return Rect{area.left, area.top, area.right, area.bottom};
    };
    const auto isAround = [&] {
        const Rect outer = place(tested.pin.shadow());
        const Rect inner = tested.window();
        const int margin = inner.left - outer.left;
        return margin > 0 && outer == Rect{inner.left - margin, inner.top - margin, inner.right + margin, inner.bottom + margin};
    };
    CHECK(shadow && IsWindowVisible(shadow) && isAround() && GetWindow(tested.pin.window(), GW_HWNDNEXT) == shadow);
    const auto style = GetWindowLongPtrW(shadow, GWL_EXSTYLE);
    CHECK((style & WS_EX_TRANSPARENT) != 0 && (style & WS_EX_LAYERED) != 0 && (style & WS_EX_NOACTIVATE) != 0 && (style & WS_EX_TOOLWINDOW) != 0);
    tested.send(WM_KEYDOWN, VK_RIGHT);
    CHECK(tested.window().left == Snipped.left + 1 && isAround());
    tested.send(WM_KEYDOWN, VK_ADD);
    CHECK(!tested.pin.shape().isRealSize() && isAround());
    const Tested other;  // comes above both
    CHECK(GetWindow(tested.pin.window(), GW_HWNDNEXT) == shadow);
    tested.pin.bringForward();
    CHECK(GetWindow(tested.pin.window(), GW_HWNDNEXT) == shadow);
    HWND below = shadow;  // windows of other programs may lie between them
    while (below && below != other.pin.window()) {
        below = GetWindow(below, GW_HWNDNEXT);
    }
    CHECK(below);

    tested.pin.setOnEveryDesktop(false);
    // Never in Alt+Tab, where the pin is now
    CHECK(tested.pin.shadow() && (GetWindowLongPtrW(tested.pin.shadow(), GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0 && isAround());
    CHECK(IsWindowVisible(tested.pin.shadow()));
    ShowWindow(tested.pin.window(), SW_HIDE);
    CHECK(!IsWindowVisible(tested.pin.shadow()));
    ShowWindow(tested.pin.window(), SW_SHOWNOACTIVATE);
    CHECK(IsWindowVisible(tested.pin.shadow()));
    tested.pin.setFrame({.border = 1, .hasShadow = false});
    CHECK(!tested.pin.shadow());
    tested.pin.setFrame({});
    WindowsLook contrast = readWindowsLook();
    contrast.highContrast = true;
    tested.pin.setLook(contrast);
    CHECK(!tested.pin.shadow());
    tested.pin.setFrame({.border = 0});
    CHECK(edge() == line);  // always a line there

    Tested freeform(plain(0x00000000));  // nothing around it but the shadow
    CHECK(!freeform.pin.canHaveBorder() && freeform.window() == Snipped && freeform.pin.shadow());
}

// What is really there, on every kind of machine.
void isDrawnAtOnce() {
    const Tested tested(plain(0xFF336699));
    const Image image = test::printed(tested.pin.window());
    CHECK((pixelOf(image, static_cast<int>(image.width()) / 2, static_cast<int>(image.height()) / 2) & 0xFFFFFF) == 0x336699);
}

// The same pin again, put together by the graphics chip.
void looksTheSameWhenItPlays() {
    Tested tested(plain(0xFF336699), true);
    const int edge = (tested.window().width() - 200) / 2;
    WindowsLook look = readWindowsLook();
    look.highContrast = false;
    look.accent = look::rgb(0xC03010);
    tested.pin.setLook(look);
    std::uint32_t border = 0xC03010;
    const auto isAt = [&](std::uint32_t color, Size size) {
        const Image image = test::printed(tested.pin.window());
        const auto shown = [&](int x, int y) { return pixelOf(image, x, y) & 0xFFFFFF; };
        const int right = static_cast<int>(image.width()) - 1;
        const int bottom = static_cast<int>(image.height()) - 1;
        return right + 1 == size.width + 2 * edge && bottom + 1 == size.height + 2 * edge && shown(edge, edge) == color &&
               shown(right / 2, bottom / 2) == color && shown(right - edge, bottom - edge) == color &&
               shown(0, bottom / 2) == border && shown(right, bottom / 2) == border && shown(right / 2, 0) == border && shown(right / 2, bottom) == border;
    };
    CHECK(isAt(0x336699, {200, 100}));
    tested.pin.setFrame({.isAccent = false});
    border = 0x6E6E6E;
    tested.pin.setPicture(plain(0xFF20C040));
    CHECK(isAt(0x20C040, {200, 100}) && tested.pin.shape().area() == Snipped);
    tested.send(WM_MOUSEWHEEL, Tested::wheel(2 * WHEEL_DELTA), 300, 200);
    CHECK(isAt(0x20C040, {242, 121}));
    tested.pin.setPicture(plain(0xFF336699));
    tested.send(WM_MOUSEWHEEL, Tested::wheel(-4 * WHEEL_DELTA), 300, 200);
    CHECK(isAt(0x336699, {165, 83}));
    tested.pin.toRealSize();
    tested.pin.setPicture(plain(0xFFAA5500, 80, 60));  // cropped in the editor
    CHECK(isAt(0xAA5500, {80, 60}));
    tested.pin.setOnEveryDesktop(false);
    CHECK((GetWindowLongPtrW(tested.pin.window(), GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_TOPMOST)) == WS_EX_TOPMOST);
    CHECK(isAt(0xAA5500, {80, 60}));

    // The graphics chip is reset.
    Tested::painter.makeAgain();
    tested.pin.setPicture(plain(0xFF112233, 80, 60));
    CHECK(isAt(0x112233, {80, 60}));

    // Faded, over black
    tested.send(WM_MOUSEWHEEL, Tested::wheel(-5 * WHEEL_DELTA, true), 300, 200);
    tested.pin.setPicture(plain(0xFFFFFFFF, 80, 60));
    const std::uint32_t half = pixelOf(test::printed(tested.pin.window()), 40, 30) & 0xFF;
    CHECK(half >= 0x7E && half <= 0x82);
    // Once more, and this one is paused, so no picture comes. Windows asks for it to be drawn again.
    Tested::painter.makeAgain();
    tested.send(WM_PAINT, 0);
    CHECK((pixelOf(test::printed(tested.pin.window()), 40, 30) & 0xFF) == half);
}

void saysHowQuickItIs() {
    using Clock = std::chrono::steady_clock;
    const auto screen = std::make_shared<const Image>(samplePage(1920, 1080));
    const auto ms = [](Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
    auto start = Clock::now();
    for (const auto& picture : {screen, screen, screen, plain(0xFF336699, 500, 400), plain(0xFF336699, 500, 400)}) {
        start = Clock::now();
        const Tested tested(picture);
        std::printf("a pin of %u x %u is there after %.0f ms\n", picture->width(), picture->height(), ms(start));
    }
    PinWindow large(Tested::painter, {.closed = [] {}, .menuWanted = [](POINT) {}, .keyWithCtrl = [](std::uint8_t, bool) { return false; }, .clicked = [] {}}, screen, {0, 0, 1920, 1080},
                    readWindowsLook(), {.name = L"large", .unseen = true});
    for (const int direction : {-1, 1}) {
        start = Clock::now();
        for (int i = 0; i < 5; ++i) {
            SendMessageW(large.window(), WM_MOUSEWHEEL, Tested::wheel(direction * WHEEL_DELTA), MAKELPARAM(500, 500));
        }
        std::printf("zooming it takes %.0f ms for each step\n", ms(start) / 5);
    }
    start = Clock::now();
    for (int i = 0; i < 5; ++i) {
        SendMessageW(large.window(), WM_MOUSEWHEEL, Tested::wheel(-WHEEL_DELTA, true), MAKELPARAM(500, 500));
    }
    std::printf("fading it takes %.1f ms for each step\n", ms(start) / 5);

    PinWindow playing(Tested::painter, {.closed = [] {}, .menuWanted = [](POINT) {}, .keyWithCtrl = [](std::uint8_t, bool) { return false; }, .clicked = [] {}}, screen,
                      {0, 0, 1920, 1080}, readWindowsLook(), {.name = L"playing", .plays = true, .unseen = true});
    const auto other = plain(0xFF336699, 1920, 1080);
    constexpr int Frames = 50;
    std::chrono::duration<double, std::milli> spent{};
    for (int i = 0; i < Frames; ++i) {
        start = Clock::now();
        playing.setPicture(i % 2 == 0 ? other : screen);
        spent += Clock::now() - start;
        DwmFlush();
    }
    std::printf("the next picture of a GIF takes %.1f ms\n", spent.count() / Frames);
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    coversExactlyWhatWasSnipped();
    movesZoomsAndFades();
    looksLikeTheSnip();
    changesWhatIsAroundIt();
    isDrawnAtOnce();
    looksTheSameWhenItPlays();
    saysHowQuickItIs();
    return test::checkResult();
}
