// The layers of the snip view, put together by Windows itself, in a window that never reaches the
// screen.

#include "Check.h"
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
    std::uint32_t value = 0;
    std::memcpy(&value, image.row(static_cast<std::uint32_t>(y)).data() + static_cast<std::size_t>(x) * Image::BytesPerPixel,
                sizeof value);
    return value & 0xFFFFFF;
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

    // As Windows puts it together, over black where nothing is.
    [[nodiscard]] Image print() const {
        DwmFlush();
        DwmFlush();
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), Screen.width(), -Screen.height(), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        HDC const memory = CreateCompatibleDC(nullptr);
        HBITMAP const bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ const before = SelectObject(memory, bitmap);
        CHECK(PrintWindow(window, memory, PW_RENDERFULLCONTENT));
        GdiFlush();
        Image image(static_cast<std::uint32_t>(Screen.width()), static_cast<std::uint32_t>(Screen.height()));
        std::memcpy(image.pixels().data(), bits, image.pixels().size());
        SelectObject(memory, before);
        DeleteObject(bitmap);
        DeleteDC(memory);
        return image;
    }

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
        movesWhatWasDrawnOnce(device);
        costsNextToNothing(device);
    }
    return test::checkResult();
}
