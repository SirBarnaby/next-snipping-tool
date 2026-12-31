// The layers of the snip view, put together by Windows itself, in a window that never reaches the
// screen.

#include "Check.h"
#include "Printed.h"
#include "capture/Screen.h"
#include "view/ScreenLayers.h"

#include <dwmapi.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace snip;
using namespace snip::view;

namespace {

constexpr Rect Screen{4000, 100, 4400, 400};  // where no screen is

std::uint32_t pixel(const Image& image, int x, int y) {
    return test::pixelOf(image, x, y) & 0xFFFFFF;
}

Image plain(std::uint32_t color, int width, int height) {
    Image image(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    std::fill_n(reinterpret_cast<std::uint32_t*>(image.pixels().data()), std::size_t{image.width()} * image.height(), color);
    return image;
}

struct Tested {
    Tested() {
        WNDCLASSW description{};
        description.lpfnWndProc = DefWindowProcW;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = L"SnippingTestLayers";
        RegisterClassW(&description);
        window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, description.lpszClassName, L"",
                                 WS_POPUP, Screen.left, Screen.top, Screen.width(), Screen.height(), nullptr, nullptr,
                                 description.hInstance, nullptr);
        const BOOL yes = TRUE;
        DwmSetWindowAttribute(window, DWMWA_CLOAK, &yes, sizeof yes);
        ShowWindow(window, SW_SHOWNOACTIVATE);
    }
    ~Tested() { DestroyWindow(window); }

    [[nodiscard]] Image print() const { return test::printed(window); }

    HWND window = nullptr;
};

constexpr std::uint32_t Bright = 0xFFFFFF;
constexpr std::uint32_t Dimmed = 0x666666;  // white at 40%
constexpr std::uint32_t Line = 0x0078D7;
constexpr std::uint32_t Edge = 0xFF8000;  // no edge has this color, so it can't be mistaken

void leavesAHole() {
    const auto parts = around({0, 0, 100, 80}, {20, 10, 50, 40});
    int covered = 0;
    for (const Rect& part : parts) {
        covered += part.width() * part.height();
        CHECK(part.intersected({20, 10, 50, 40}).empty());
    }
    CHECK(covered == 100 * 80 - 30 * 30);
    CHECK((around({0, 0, 100, 80}, {}) == std::array<Rect, 4>{Rect{0, 0, 100, 80}}));
    CHECK((around({0, 0, 100, 80}, {200, 200, 300, 300}) == std::array<Rect, 4>{Rect{0, 0, 100, 80}}));  // another screen
}

void showsAnAreaToThePixel(const graphics::Device& device) {
    Tested tested;
    ScreenLayers layers(device, tested.window, Screen);
    layers.setLines({.line = look::rgb(Line), .edge = look::rgb(Edge)});
    layers.show();
    CHECK(pixel(tested.print(), 200, 150) == 0);  // nothing yet

    const auto white = capture::ScreenPicture{.texture = graphics::makeTexture(device, 400, 300, false), .screen = Screen};
    const Image page = plain(0xFFFFFFFF, 400, 300);
    device.context->UpdateSubresource(white.texture.Get(), 0, nullptr, page.pixels().data(), static_cast<UINT>(page.stride()), 0);
    layers.setPicture(&white);
    layers.dim(std::nullopt, true);
    layers.show();
    Image seen = tested.print();
    CHECK(pixel(seen, 0, 0) == Dimmed && pixel(seen, 399, 299) == Dimmed && pixel(seen, 200, 150) == Dimmed);

    // The first and the last pixel of the area are bright, and the lines lie outside it.
    layers.dim(Rect{4100, 200, 4200, 250}, true);
    layers.show();
    seen = tested.print();
    CHECK(pixel(seen, 100, 100) == Bright && pixel(seen, 199, 149) == Bright);
    CHECK(pixel(seen, 99, 120) == Line && pixel(seen, 200, 120) == Line && pixel(seen, 150, 99) == Line && pixel(seen, 150, 150) == Line);
    CHECK(pixel(seen, 98, 120) == Edge && pixel(seen, 201, 120) == Edge && pixel(seen, 150, 98) == Edge && pixel(seen, 150, 151) == Edge);
    CHECK(pixel(seen, 97, 120) == Dimmed && pixel(seen, 202, 120) == Dimmed && pixel(seen, 150, 97) == Dimmed);

    // One that goes on beyond this screen ends at its edge.
    layers.dim(Rect{3900, 0, 4010, 120}, true);
    layers.show();
    seen = tested.print();
    CHECK(pixel(seen, 0, 0) == Bright && pixel(seen, 9, 19) == Bright && pixel(seen, 10, 5) == Line && pixel(seen, 300, 200) == Dimmed);

    layers.dim(std::nullopt, true);
    layers.guide(Point{4300, 350});
    layers.show();
    seen = tested.print();
    CHECK(pixel(seen, 300, 0) == Line && pixel(seen, 301, 0) == Edge && pixel(seen, 299, 0) == Dimmed);
    CHECK(pixel(seen, 0, 250) == Line && pixel(seen, 0, 251) == Edge && pixel(seen, 300, 250) == Line);
    layers.guide(Point{5000, 350});  // on another screen
    layers.show();
    CHECK(pixel(tested.print(), 0, 250) == Dimmed);

    layers.clear();
    layers.show();
    CHECK(pixel(tested.print(), 200, 150) == 0);
}

// As it was read from Windows' own tool at 100%, from outside to inside.
void hasTheEdgeOfWindows(const graphics::Device& device) {
    Tested tested;
    ScreenLayers layers(device, tested.window, Screen);
    layers.setLines({.line = look::rgb(Line), .edge = look::rgb(Edge), .likeWindows = 100});
    const auto red = capture::ScreenPicture{.texture = graphics::makeTexture(device, 400, 300, false), .screen = Screen};
    const Image page = plain(0xFFE81123, 400, 300);
    device.context->UpdateSubresource(red.texture.Get(), 0, nullptr, page.pixels().data(), static_cast<UINT>(page.stride()), 0);
    layers.setPicture(&red);
    layers.dim(Rect{4100, 200, 4200, 250}, true);
    layers.show();
    Image seen = tested.print();
    const auto isLike = [&](int x, int y, std::uint32_t wanted) {
        const std::uint32_t found = pixel(seen, x, y);
        bool isSame = true;
        for (int shift = 0; shift < 24; shift += 8) {
            isSame = isSame && std::abs(static_cast<int>(found >> shift & 0xFF) - static_cast<int>(wanted >> shift & 0xFF)) <= 1;
        }
        if (!isSame) {
            std::printf("at %d, %d there is %06X, and Windows has %06X\n", x, y, found, wanted);
        }
        return isSame;
    };
    constexpr std::uint32_t Across[] = {0x5D070E, 0x5E0910, 0x691920, 0x844349, 0xFFFFFF, 0xEE4B58, 0xEA2333, 0xE81325, 0xE81123};
    for (int i = 0; i < static_cast<int>(std::size(Across)); ++i) {
        CHECK(isLike(96 + i, 125, Across[i]) && isLike(150, 96 + i, Across[i]));            // the line is on the first pixel
        CHECK(isLike(204 - i, 125, Across[i]) && isLike(150, 154 - i, Across[i]));          // and on the first one beyond it
    }
    // The corners are weaker outside and not twice as strong inside.
    CHECK((pixel(seen, 99, 99) >> 8 & 0xFF) == 32 && (pixel(seen, 201, 151) >> 8 & 0xFF) == 32);
    CHECK((pixel(seen, 101, 101) >> 8 & 0xFF) == 110 && (pixel(seen, 199, 149) >> 8 & 0xFF) == 110 && (pixel(seen, 199, 101) >> 8 & 0xFF) == 110);

    // However small the area is, the line goes once around it and no further.
    for (const auto& [width, height] : {std::pair(1, 1), std::pair(3, 4), std::pair(9, 100), std::pair(100, 14), std::pair(15, 15)}) {
        layers.dim(Rect{4100, 110, 4100 + width, 110 + height}, true);
        layers.show();
        seen = tested.print();
        bool isRight = true;
        for (int x = -2; x <= width + 2; ++x) {
            for (int y = -2; y <= height + 2; ++y) {
                const bool isOnLine = ((x == 0 || x == width) && y >= 0 && y <= height) || ((y == 0 || y == height) && x >= 0 && x <= width);
                isRight = isRight && (pixel(seen, 100 + x, 10 + y) == 0xFFFFFF) == isOnLine;
            }
        }
        CHECK(isRight);
    }
    // Around a window it lies on the last pixels too, and not beyond them.
    layers.dim(Rect{4100, 200, 4200, 250}, true, true);
    layers.show();
    seen = tested.print();
    CHECK(pixel(seen, 100, 125) == 0xFFFFFF && pixel(seen, 199, 125) == 0xFFFFFF && pixel(seen, 200, 125) != 0xFFFFFF);
    CHECK(pixel(seen, 150, 100) == 0xFFFFFF && pixel(seen, 150, 149) == 0xFFFFFF && pixel(seen, 150, 150) != 0xFFFFFF);
    layers.dim(std::nullopt, true);
    layers.show();
    CHECK(pixel(tested.print(), 100, 10) == 0x5D070E);

    // At 300% the line has three pixels, still inside of the same place. The glow goes on for longer.
    layers.setLines({.line = look::rgb(Line), .edge = look::rgb(Edge), .likeWindows = 300});
    layers.dim(Rect{4100, 200, 4200, 250}, true);
    layers.show();
    seen = tested.print();
    for (int i = 96; i < 105; ++i) {
        const bool isOnLine = i >= 100 && i < 103;
        CHECK((pixel(seen, i, 125) == 0xFFFFFF) == isOnLine && (pixel(seen, 300 - i, 125) == 0xFFFFFF) == isOnLine);
        CHECK((pixel(seen, 150, i) == 0xFFFFFF) == isOnLine && (pixel(seen, 150, 250 - i) == 0xFFFFFF) == isOnLine);
    }
    CHECK(isLike(87, 125, 0x5D070E) && pixel(seen, 94, 125) != 0x5D070E);
}

void movesWhatWasDrawnOnce(const graphics::Device& device) {
    Tested tested;
    ScreenLayers layers(device, tested.window, Screen);
    layers.dim(std::nullopt, false);
    layers.drawToolbar(plain(0xFF00FF00, 40, 20));
    layers.placeToolbar(Point{4010, 110});
    layers.drawPanel(plain(0xFF0000FF, 30, 30));
    layers.placePanel(Point{4040, 120});  // partly below the toolbar
    layers.show();
    Image seen = tested.print();
    CHECK(pixel(seen, 10, 10) == 0x00FF00 && pixel(seen, 49, 29) == 0x00FF00 && pixel(seen, 50, 29) == 0x0000FF);
    CHECK(pixel(seen, 69, 49) == 0x0000FF && pixel(seen, 70, 49) == 0);

    layers.placePanel(Point{4390, 390});  // half of it is beyond the screen
    layers.drawToolbar(plain(0xFFFF0000, 60, 20));  // wider now, at the same place
    layers.placeToolbar(Point{4010, 110});
    layers.show();
    seen = tested.print();
    CHECK(pixel(seen, 399, 299) == 0x0000FF && pixel(seen, 389, 295) == 0 && pixel(seen, 60, 25) == 0xFF0000);
    layers.placeToolbar(std::nullopt);
    layers.placePanel(std::nullopt);
    layers.show();
    seen = tested.print();
    CHECK(pixel(seen, 399, 299) == 0 && pixel(seen, 60, 25) == 0);

    // A line by hand grows bit by bit.
    const auto dot = [&](int x, int y) {
        layers.drawFreeform(plain(0xFF00FFFF, 4, 1), {Screen.left + x, Screen.top + y});
        layers.show();
    };
    dot(20, 20);
    dot(100, 50);
    seen = tested.print();
    CHECK(pixel(seen, 21, 20) == 0x00FFFF && pixel(seen, 102, 50) == 0x00FFFF && pixel(seen, 60, 40) == 0);
    layers.removeFreeform();
    layers.show();
    CHECK(pixel(tested.print(), 21, 20) == 0);
    dot(200, 200);  // another line, without the one before
    seen = tested.print();
    CHECK(pixel(seen, 201, 200) == 0x00FFFF && pixel(seen, 21, 20) == 0);
}

// Windows itself does all of it, so this only looks on.
void fadesAndSlides(const graphics::Device& device) {
    namespace motion = snip::motion;
    using namespace motion::view;
    Tested tested;
    ScreenLayers layers(device, tested.window, Screen);
    const auto white = capture::ScreenPicture{.texture = graphics::makeTexture(device, 400, 300, false), .screen = Screen};
    const Image page = plain(0xFFFFFFFF, 400, 300);
    device.context->UpdateSubresource(white.texture.Get(), 0, nullptr, page.pixels().data(), static_cast<UINT>(page.stride()), 0);
    layers.setPicture(&white);
    layers.dim(std::nullopt, true);
    layers.drawToolbar(plain(0xFF00FF00, 40, 20));
    layers.placeToolbar(Point{4010, 101});
    layers.fadeDimming(motion::staysAt(0.5));
    layers.moveToolbar(motion::staysAt(-1), motion::staysAt(1));
    layers.show();
    const auto darkness = [](const Image& seen) { return 255 - static_cast<int>(pixel(seen, 200, 150) & 0xFF); };
    const auto bottom = [](const Image& seen) {  // of the toolbar, or 0 if it can't be seen
        int y = 299;
        while (y >= 0 && (pixel(seen, 20, y) & 0xFF) == (pixel(seen, 200, y) & 0xFF)) {
            --y;
        }
        return y + 1;
    };
    Image seen = tested.print();
    CHECK(std::abs(darkness(seen) - 77) <= 1 && bottom(seen) == 0);  // half of 60%

    // Goes on from there to all of it, and the toolbar comes down.
    layers.fadeDimming(DimmingComes);
    layers.moveToolbar(ToolbarComes, ToolbarIsSolid);
    layers.show();
    const auto start = std::chrono::steady_clock::now();
    const auto since = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); };
    int darker = 0;
    int lower = 0;
    int steps = 0;
    while (since() < 600) {
        seen = tested.print();
        CHECK(darkness(seen) >= darker && bottom(seen) >= lower);
        steps += darkness(seen) != darker || bottom(seen) != lower ? 1 : 0;
        darker = darkness(seen);
        lower = bottom(seen);
        std::printf("%.0f ms: %d dark, toolbar to %d\n", since(), darker, lower);
    }
    CHECK(darker == 153 && lower == 21 && steps > 3);

    // Only what fades is left, and then nothing.
    layers.clearStill();
    layers.dim(Rect{4100, 200, 4200, 250}, true);
    layers.fadeDimming(DimmingGoes);
    layers.fadeEdge(EdgeGoes);
    layers.moveToolbar(ToolbarGoes, ToolbarFades);
    layers.flash(Screen, 4);
    layers.show();
    int brightest = 0;
    int edge = 0;
    const auto leaving = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - leaving < std::chrono::milliseconds(600)) {
        seen = tested.print();
        brightest = std::max(brightest, static_cast<int>(pixel(seen, 150, 125) & 0xFF));
        edge = std::max(edge, static_cast<int>(pixel(seen, 3, 3) & 0xFF));
    }
    std::printf("the light goes up to %d, its edge to %d\n", brightest, edge);
    CHECK(brightest > 20 && brightest <= 103 && edge > brightest);
    CHECK(pixel(seen, 150, 125) == 0 && pixel(seen, 3, 3) == 0 && pixel(seen, 99, 125) == 0 && bottom(seen) == 0);
}

void costsNextToNothing(const graphics::Device& device) {
    Tested tested;
    ScreenLayers layers(device, tested.window, Screen);
    std::vector<double> times;
    for (int i = 0; i < 300; ++i) {
        const auto start = std::chrono::steady_clock::now();
        layers.dim(Rect{4010, 110, 4020 + i, 120 + i / 2}, true);
        layers.guide(Point{4020 + i, 120 + i / 2});
        layers.show();
        times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        if (i % 10 == 0) {
            DwmFlush();
        }
    }
    std::ranges::sort(times);
    std::printf("one move: %.3f ms, at the slowest 1 in 100 %.3f ms\n", times[150], times[297]);
}

}  // namespace

int main() {
    leavesAHole();
    const auto screens = capture::findScreens();
    CHECK(!screens.empty());
    if (!screens.empty()) {
        const auto device = graphics::createDevice(screens.front().adapter.Get());
        showsAnAreaToThePixel(device);
        hasTheEdgeOfWindows(device);
        movesWhatWasDrawnOnce(device);
        fadesAndSlides(device);
        costsNextToNothing(device);
    }
    return test::checkResult();
}
