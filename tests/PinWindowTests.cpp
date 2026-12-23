// A real pin that never reaches the screen. The mouse and the keys are messages to it alone.

#include "Check.h"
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

namespace {

constexpr Rect Snipped{300, 200, 500, 300};

std::shared_ptr<const Image> plain(std::uint32_t color, std::uint32_t width = 200, std::uint32_t height = 100) {
    Image image(width, height);
    std::fill_n(reinterpret_cast<std::uint32_t*>(image.pixels().data()), std::size_t{width} * height, color);
    return std::make_shared<const Image>(std::move(image));
}

std::uint32_t pixel(const Image& image, std::uint32_t x, std::uint32_t y) {
    std::uint32_t value = 0;
    std::memcpy(&value, image.row(y).data() + x * Image::BytesPerPixel, sizeof value);
    return value;
}

Image drawPin(const Image& picture, Size size, int edge, look::Color accent, Fonts& fonts) {
    return drawImage({size.width + 2 * edge, size.height + 2 * edge}, fonts, [&](const Canvas& canvas, ID2D1RenderTarget& target) {
        paintPin(canvas, target, toBitmap(target, multipliedByAlpha(picture)).Get(), size, edge, accent);
    });
}

struct Tested {
    explicit Tested(std::shared_ptr<const Image> picture = plain(0xFF336699))
        : pin(painter, {.closed = [this] { heard.emplace_back(L"closed"); },
               .menuWanted = [this](POINT at) { heard.push_back(L"menu " + std::to_wstring(at.x) + L" " + std::to_wstring(at.y)); },
               .copyWanted = [this] { heard.emplace_back(L"copy"); }},
              std::move(picture), Snipped, readWindowsLook(), {.name = L"Screenshot 1", .unseen = true}) {}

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
    const int edge = 3 * look::scaled(look::LineWidth, GetDpiForWindow(tested.pin.window()));
    CHECK((tested.window() == Rect{300 - edge, 200 - edge, 500 + edge, 300 + edge}));
    const auto style = GetWindowLongPtrW(tested.pin.window(), GWL_EXSTYLE);
    CHECK((style & WS_EX_TOPMOST) != 0 && (style & WS_EX_TOOLWINDOW) != 0 && (style & WS_EX_APPWINDOW) == 0);
    CHECK(!isOutOfPictures(tested.pin.window()));  // it is part of what people see
    CHECK(GetForegroundWindow() != tested.pin.window());
    tested.pin.setOnEveryDesktop(false);
    CHECK((GetWindowLongPtrW(tested.pin.window(), GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0 && IsWindowVisible(tested.pin.window()));
    CHECK(GetWindow(tested.pin.window(), GW_OWNER) != nullptr);  // so it has no place in the taskbar
}

void movesZoomsAndFades() {
    Tested tested;
    tested.send(WM_LBUTTONDOWN, MK_LBUTTON, 20, 20);
    tested.send(WM_MOUSEMOVE, MK_LBUTTON, 120, 70);
    CHECK((tested.pin.shape().area() == Rect{400, 250, 600, 350}));
    tested.send(WM_LBUTTONUP, 0, 20, 20);
    tested.send(WM_MOUSEMOVE, 0, 60, 60);  // no longer held
    CHECK((tested.pin.shape().area() == Rect{400, 250, 600, 350}));

    tested.send(WM_MOUSEWHEEL, Tested::wheel(WHEEL_DELTA), 400, 250);  // on the desktop, as Windows sends it
    CHECK((tested.pin.shape().area() == Rect{400, 250, 620, 360}));
    for (int i = 0; i < 4; ++i) {  // a touchpad
        tested.send(WM_MOUSEWHEEL, Tested::wheel(-WHEEL_DELTA / 4), 400, 250);
    }
    CHECK((tested.pin.shape().area() == Rect{400, 250, 600, 350}));
    tested.send(WM_MOUSEWHEEL, Tested::wheel(-2 * WHEEL_DELTA, true), 400, 250);
    CHECK(tested.pin.shape().opacity() == 80 && tested.pin.shape().isRealSize());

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
    const Image drawn = drawPin(*plain(0xFF336699), {200, 100}, 3, accent, fonts);
    CHECK(drawn.width() == 206 && drawn.height() == 106);
    CHECK(pixel(drawn, 100, 50) == 0xFF336699 && pixel(drawn, 3, 3) == 0xFF336699 && pixel(drawn, 202, 102) == 0xFF336699);
    CHECK(pixel(drawn, 2, 50) == 0xFFFFFFFF && pixel(drawn, 1, 50) == 0xFF0078D7 && pixel(drawn, 0, 50) == 0xFF000000);
    CHECK(pixel(drawPin(*plain(0xFF336699), {100, 50}, 0, accent, fonts), 50, 25) == 0xFF336699);

    // A freeform one has no line around it, and what is outside can be seen through.
    Tested freeform(plain(0x00000000));
    CHECK(freeform.window() == Snipped);
    CHECK(pixel(drawPin(*plain(0x80FF0000), {200, 100}, 0, accent, fonts), 50, 25) == 0x80800000);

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
    PinWindow large(Tested::painter, {.closed = [] {}, .menuWanted = [](POINT) {}, .copyWanted = [] {}}, screen, {0, 0, 1920, 1080},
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
    saysHowQuickItIs();
    return test::checkResult();
}
