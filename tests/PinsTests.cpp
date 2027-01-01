// Pins that never reach the screen: GIFs in them, and how they leave. The mouse is a message to them alone.

#include "Check.h"
#include "OnWindows.h"
#include "Printed.h"
#include "app/Pins.h"
#include "recorder/RecordingFiles.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"
#include "win/Clock.h"
#include "win/Inbox.h"

#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>

using namespace snip;
using namespace snip::app;
using recorder::Hundredths;

namespace {

Image plain(std::uint32_t color, std::uint32_t width, std::uint32_t height) {
    Image image(width, height);
    std::fill_n(reinterpret_cast<std::uint32_t*>(image.pixels().data()), std::size_t{width} * height, 0xFF000000 | color);
    return image;
}

// Each color for 40 ms
std::filesystem::path gifOf(const std::filesystem::path& file, const std::vector<std::uint32_t>& colors, std::uint32_t width,
                            std::uint32_t height) {
    recorder::gif::EncodingThreads threads(2);
    recorder::GifFile out(file);
    recorder::gif::GifEncoder encoder(width, height, out, threads);
    int time = 0;
    for (const std::uint32_t color : colors) {
        encoder.add(plain(color, width, height), Hundredths(4 * time++));
    }
    encoder.finish(Hundredths(4 * time));
    return file;
}

constexpr SnipNumber Gif = 7;
constexpr Rect Where{300, 200, 360, 240};

struct Tested {
    explicit Tested(bool animations = true)
        : pins({.openMenu = [](SnipNumber, POINT) {},
                .press = [](SnipNumber, std::uint8_t, bool) { return false; },
                .later = [this](std::function<void()> work) { inbox.add(std::move(work)); }},
               true) {
        WindowsLook look;
        look.animations = animations;
        pins.setLook(look);
    }
    void pin() { pins.add(Gif, Pins::Kind::Gif, std::make_shared<const Image>(plain(0x808080, 60, 40)), Where, L"GIF"); }
    [[nodiscard]] std::uint32_t color() const {
        const Image image = test::printed(pins.find(Gif)->window());
        return test::pixelOf(image, static_cast<int>(image.width() / 2), static_cast<int>(image.height() / 2)) & 0xFFFFFF;
    }
    // The colors that it shows within this time.
    std::set<std::uint32_t> watch(DWORD ms) {
        std::set<std::uint32_t> seen;
        const ULONGLONG end = GetTickCount64() + ms;
        while (GetTickCount64() < end) {
            test::handleMessages();
            seen.insert(color());
        }
        return seen;
    }
    // It goes through all of them, and shows nothing else.
    bool shows(const std::set<std::uint32_t>& colors) {
        std::set<std::uint32_t> seen;
        return test::waitFor(
                   [&] {
                       seen.insert(color());
                       return std::ranges::includes(seen, colors);
                   },
                   test::handleMessages) &&
               seen == colors;
    }
    // It gets there, and then nothing moves any more.
    bool staysAt(std::uint32_t wanted) {
        const bool isThere = test::waitFor([&] { return color() == wanted; }, test::handleMessages);
        const auto after = watch(300);
        if (!isThere || after != std::set{wanted}) {
            std::printf("wanted %06X, and it is %06X at last, after %zu colors\n", wanted, color(), after.size());
        }
        return isThere && after == std::set{wanted};
    }
    void click() const {
        SendMessageW(pins.find(Gif)->window(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 20));
        SendMessageW(pins.find(Gif)->window(), WM_LBUTTONUP, 0, MAKELPARAM(20, 20));
    }

    Inbox inbox;
    Pins pins;
};

const std::set<std::uint32_t> All{0xC02020, 0x20C020, 0x2020C0};
const std::uint32_t First = *All.begin();

void playsUntilItIsClicked(const test::OwnFolder& folder) {
    const auto file = gifOf(folder / L"a.gif", {All.begin(), All.end()}, 60, 40);
    Tested tested;
    tested.pin();
    CHECK(tested.color() == 0x808080);  // it is still being finished
    tested.pins.play(Gif, file);
    CHECK(test::waitFor([&] { return tested.color() != 0x808080; }, test::handleMessages));
    CHECK(tested.shows(All) && tested.pins.isPlaying(Gif) == true);
    CHECK(tested.pins.find(Gif)->shape().area() == Where);

    tested.click();
    CHECK(tested.pins.isPlaying(Gif) == false);
    (void)tested.watch(100);  // one may have been on its way
    CHECK(tested.watch(400).size() == 1);
    tested.click();
    CHECK(tested.pins.isPlaying(Gif) == true && tested.shows(All));

    // While an area is chosen, and the screen is off as well for a while
    tested.pins.rest(Pins::Rest::Choosing, true);
    tested.pins.rest(Pins::Rest::ScreenIsOff, true);
    tested.pins.rest(Pins::Rest::Choosing, false);
    (void)tested.watch(100);
    CHECK(tested.watch(400).size() == 1 && tested.pins.isPlaying(Gif) == true);
    tested.pins.rest(Pins::Rest::ScreenIsOff, false);
    CHECK(tested.shows(All));

    // Changed in the editor, and paused
    tested.click();
    tested.pins.play(Gif, gifOf(folder / L"b.gif", {0x404040, 0xF0F0F0}, 30, 20));
    CHECK(tested.staysAt(0x404040));
    CHECK((tested.pins.find(Gif)->shape().area() == Rect{300, 200, 330, 220}));
    tested.pins.close(Gif);
    CHECK(tested.pins.count() == 0 && !tested.pins.isPlaying(Gif));
    tested.pins.play(Gif, file);  // nobody waits for it any more
}

void staysStillIfWindowsDoes(const test::OwnFolder& folder) {
    Tested tested(false);
    tested.pin();
    tested.pins.play(Gif, gifOf(folder / L"c.gif", {All.begin(), All.end()}, 60, 40));
    CHECK(tested.pins.isPlaying(Gif) == false);
    CHECK(tested.staysAt(First));
    tested.click();
    CHECK(tested.shows(All));
}

// The line around it is one piece that lies under all of it.
void showsNoLineThroughIt() {
    Tested tested;
    tested.pins.setFrame({.border = 3});
    tested.pin();
    const auto edge = [&] { return test::pixelOf(test::printed(tested.pins.find(Gif)->window()), 1, 20) & 0xFFFFFF; };
    CHECK(tested.color() == 0x808080 && edge() == 0x0078D7);
    SendMessageW(tested.pins.find(Gif)->window(), WM_MOUSEWHEEL, MAKEWPARAM(MK_CONTROL, static_cast<WORD>(-5 * WHEEL_DELTA)), 0);
    const int opacity = tested.pins.find(Gif)->shape().opacity();
    const std::uint32_t faded = tested.color();
    CHECK(opacity < 100 && std::abs(static_cast<int>(faded & 0xFF) - 0x80 * opacity / 100) <= 1);
    CHECK((faded & 0xFF) == (faded >> 8 & 0xFF) && (faded & 0xFF) == faded >> 16);
}

void saysWhatItCosts(const test::OwnFolder& folder) {
    const auto file = gifOf(folder / L"d.gif", {0x102030, 0x304050, 0x506070, 0x708090, 0x90A0B0}, 1920, 1080);
    Tested tested;
    tested.pins.add(Gif, Pins::Kind::Gif, std::make_shared<const Image>(plain(0, 1920, 1080)), {0, 0, 1920, 1080}, L"GIF");
    tested.pins.play(Gif, file);
    const auto work = [] {
        FILETIME unused;
        FILETIME kernel;
        FILETIME user;
        GetProcessTimes(GetCurrentProcess(), &unused, &unused, &kernel, &user);
        const auto of = [](const FILETIME& time) { return static_cast<double>(std::uint64_t{time.dwHighDateTime} << 32 | time.dwLowDateTime) / 1e4; };
        return of(kernel) + of(user);
    };
    const auto during = [&](DWORD ms) {
        const double before = work();
        const ULONGLONG start = GetTickCount64();
        while (GetTickCount64() - start < ms) {
            test::handleMessages();
        }
        return (work() - before) * 100 / static_cast<double>(GetTickCount64() - start);
    };
    (void)during(300);
    std::printf("a GIF as large as the screen, all of it new 25 times a second: %.1f %% of one core\n", during(2000));
    tested.pins.rest(Pins::Rest::Choosing, true);
    (void)during(200);
    std::printf("while it rests: %.1f %%\n", during(1000));
}

constexpr SnipNumber White = 3;

// How much of it shows on black: how bright it is in the middle, and how wide where it is at least half as bright.
struct Look {
    explicit Look(HWND window) {
        const Image image = test::printed(window);
        const int y = static_cast<int>(image.height()) / 2;
        const auto at = [&](int x) { return static_cast<int>(test::pixelOf(image, x, y) & 0xFF); };
        light = at(static_cast<int>(image.width()) / 2);
        for (int x = 0; x < static_cast<int>(image.width()); ++x) {
            width += light > 0 && at(x) * 2 >= light ? 1 : 0;
        }
    }
    int light = 0;
    int width = 0;
};

void leavesLikeAWindow() {
    Tested tested;
    tested.pins.setFrame({.border = 0});
    const auto pin = [&](SnipNumber snip) {
        tested.pins.add(snip, Pins::Kind::Snip, std::make_shared<const Image>(plain(0xFFFFFF, 400, 300)), {300, 200, 700, 500}, L"Screenshot 1");
        return tested.pins.find(snip)->window();
    };
    HWND const window = pin(White);
    HWND const shadow = tested.pins.find(White)->shadow();
    RECT around{};
    GetWindowRect(shadow, &around);
    tested.pins.close(White);
    // Gone for everybody who asks. On the screen the picture takes its place first.
    CHECK(tested.pins.count() == 0 && !tested.pins.find(White) && tested.pins.leaving().count() == 1 && IsWindow(window));
    HWND const picture = tested.pins.leaving().window(0);
    RECT place{};
    GetWindowRect(picture, &place);
    CHECK(EqualRect(&place, &around));
    const auto style = GetWindowLongPtrW(picture, GWL_EXSTYLE);
    CHECK((style & WS_EX_TRANSPARENT) != 0 && (style & WS_EX_LAYERED) != 0 && (style & WS_EX_NOACTIVATE) != 0 && (style & WS_EX_TOOLWINDOW) != 0);
    SetWindowLongPtrW(picture, GWL_EXSTYLE, style & ~static_cast<LONG_PTR>(WS_EX_LAYERED));  // or it can't be printed
    const Look first(picture);
    CHECK(first.light == 255 && first.width == 400);
    CHECK(test::waitFor([&] { return !IsWindow(window) && !IsWindow(shadow); }, test::handleMessages) && IsWindow(picture));
    std::vector<Look> looks;
    while (IsWindow(picture) && looks.size() < 100) {
        if (const Look now(picture); now.light > 0) {
            looks.push_back(now);
        }
        test::handleMessages();
    }
    CHECK(tested.pins.leaving().count() == 0);
    int between = 0;
    for (std::size_t i = 0; i < looks.size(); ++i) {
        std::printf("%s%d %% and %d wide", i == 0 ? "a pin leaves: " : ", ", looks[i].light * 100 / 255, looks[i].width);
        between += looks[i].light < 250 && looks[i].width < 400 ? 1 : 0;
        CHECK(looks[i].width >= 376 - 1 && (i == 0 || (looks[i].light <= looks[i - 1].light && looks[i].width <= looks[i - 1].width)));
    }
    std::puts("");
    CHECK(between > 0);

    // Closed again before it is gone, one that plays, one that is seen through, and all of them
    (void)pin(White);
    tested.pins.close(White);
    HWND const again = pin(White);
    tested.pin();
    tested.pins.add(5, Pins::Kind::Snip, std::make_shared<const Image>(40, 30), Where, L"Screenshot 2");
    CHECK(tested.pins.count() == 3 && IsWindow(again));
    tested.pins.closeAll();
    CHECK(tested.pins.count() == 0 && tested.pins.leaving().count() == 4);
    CHECK(test::waitFor([&] { return tested.pins.leaving().count() == 0 && !IsWindow(again); }, test::handleMessages));

    // Over another one, which has the keys next and comes to the front with them
    HWND const under = pin(4);
    HWND const over = pin(White);
    SetActiveWindow(over);
    tested.pins.close(White);
    HWND const leaves = tested.pins.leaving().window(0);
    CHECK(test::waitFor([&] { return !IsWindow(over); }, test::handleMessages) && IsWindow(leaves));
    HWND next = leaves;
    while (next && next != under) {
        next = GetWindow(next, GW_HWNDNEXT);
    }
    std::printf("the other pin has %s the keys\n", GetActiveWindow() == under ? "got" : "not got");
    CHECK(next == under);
    tested.pins.close(4);

    // As the program ends
    HWND const last = pin(White);
    tested.pins.close(White);
    tested.pins.end();
    CHECK(tested.pins.leaving().count() == 0 && !IsWindow(last));

    Tested still(false);  // Windows is set to move nothing
    still.pin();
    HWND const gif = still.pins.find(Gif)->window();
    still.pins.close(Gif);
    CHECK(still.pins.leaving().count() == 0 && !IsWindow(gif));
}

// The picture that takes its place looks just like it, or there would be a jump.
void leavesFromHowItLooks() {
    Image page(200, 120);
    for (std::uint32_t y = 0; y < page.height(); ++y) {
        for (std::uint32_t x = 0; x < page.width(); ++x) {
            const std::uint32_t pixel = 0xFF000000 | x << 16 | y * 2 << 8 | (x / 8 + y / 8) % 2 * 0xFF;
            std::memcpy(&page.row(y)[std::size_t{x} * Image::BytesPerPixel], &pixel, sizeof pixel);
        }
    }
    for (const int zoom : {0, 2, -2}) {
        Tested tested;
        tested.pins.setFrame({.border = 3});
        tested.pins.add(White, Pins::Kind::Snip, std::make_shared<const Image>(page), {300, 200, 500, 320}, L"Screenshot 1");
        HWND const window = tested.pins.find(White)->window();
        SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(zoom * WHEEL_DELTA)), MAKELPARAM(400, 260));
        CHECK(tested.pins.find(White)->shape().isRealSize() == (zoom == 0));
        const Image before = test::printed(window);
        RECT place{};
        GetWindowRect(window, &place);
        tested.pins.close(White);
        HWND const picture = tested.pins.leaving().window(0);
        SetWindowLongPtrW(picture, GWL_EXSTYLE, GetWindowLongPtrW(picture, GWL_EXSTYLE) & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
        const Image after = test::printed(picture);
        RECT around{};
        GetWindowRect(picture, &around);
        int most = 0;
        for (int y = 0; y < static_cast<int>(before.height()); ++y) {
            for (int x = 0; x < static_cast<int>(before.width()); ++x) {
                const std::uint32_t was = test::pixelOf(before, x, y);
                const std::uint32_t is = test::pixelOf(after, x + place.left - around.left, y + place.top - around.top);
                for (const int color : {0, 8, 16}) {
                    most = std::max(most, std::abs(static_cast<int>(was >> color & 0xFF) - static_cast<int>(is >> color & 0xFF)));
                }
            }
        }
        std::printf("zoomed by %d, no color differs by more than %d as it starts to leave\n", zoom, most);
        CHECK(most <= 3);
    }
}

void saysHowSoonItLeaves() {
    // One with a corner cut off, which its shadow follows
    Image shaped = plain(0xFFFFFF, 1600, 900);
    for (std::uint32_t y = 0; y < 300; ++y) {
        std::ranges::fill(shaped.row(y).first(std::size_t{300 - y} * Image::BytesPerPixel), std::byte{0});
    }
    const auto solid = std::make_shared<const Image>(plain(0xFFFFFF, 1600, 900));
    const auto freeform = std::make_shared<const Image>(std::move(shaped));
    const auto time = [](const char* what, const std::shared_ptr<const Image>& picture, int zoomed) {
        Tested tested;
        double slowest = 0;
        double all = 0;
        constexpr int Times = 10;
        for (int i = 0; i < Times; ++i) {
            tested.pins.add(White, Pins::Kind::Snip, picture, {0, 0, 1600, 900}, L"Screenshot 1");
            HWND const window = tested.pins.find(White)->window();
            if (zoomed != 0) {
                SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, zoomed * WHEEL_DELTA), 0);
            }
            SendMessageW(window, WM_SETFOCUS, 0, 0);
            test::handleMessages();
            Sleep(100);  // the hand is slower than that
            const Time before = now();
            tested.pins.close(White);
            const double ms = std::chrono::duration<double, std::milli>(now() - before).count();
            all += ms;
            slowest = std::max(slowest, ms);
            CHECK(test::waitFor([&] { return tested.pins.leaving().count() == 0; }, test::handleMessages));
        }
        std::printf("%s of 1600 x 900 pixels begins to leave after %.1f ms, slowest %.1f\n", what, all / Times, slowest);
    };
    time("a pin", solid, 0);
    time("a larger one", solid, 2);
    time("a smaller one", solid, -2);
    time("a freeform one", freeform, 0);
    time("a larger freeform one", freeform, 2);
}

void explainsTheFirstOne() {
    Tested tested;
    tested.pins.setFrame({.border = 0});
    const auto pin = [&](Tested& in) {
        in.pins.add(White, Pins::Kind::Snip, std::make_shared<const Image>(plain(0xFFFFFF, 400, 300)), {300, 200, 700, 500}, L"Screenshot 1");
        in.pins.explain(White);
        return in.pins.find(White)->window();
    };
    const auto isThere = [](const Tested& in) { return in.pins.hint() && IsWindowVisible(in.pins.hint()->window()); };
    tested.pins.explain(White);  // there is none yet
    CHECK(!tested.pins.hint());
    HWND window = pin(tested);
    CHECK(isThere(tested) && GetForegroundWindow() != tested.pins.hint()->window());
    HWND const hint = tested.pins.hint()->window();
    const ui::PinHintLayout layout = tested.pins.hint()->layout();
    RECT place{};
    GetWindowRect(hint, &place);
    CHECK((layout.place == Rect{place.left, place.top, place.right, place.bottom}) && layout.place.left == 300 && layout.place.top > 500);
    const auto style = GetWindowLongPtrW(hint, GWL_EXSTYLE);
    CHECK((style & WS_EX_TRANSPARENT) != 0 && (style & WS_EX_NOACTIVATE) != 0 && (style & WS_EX_TOPMOST) != 0 && (style & WS_EX_TOOLWINDOW) != 0);
    const auto opacity = [&] {
        BYTE now = 0;
        CHECK(GetLayeredWindowAttributes(hint, nullptr, &now, nullptr));
        return int{now};
    };
    CHECK(test::waitFor([&] { return opacity() == 255; }, test::handleMessages));
    const Image shown = test::drawnIn(hint);
    const WindowsLook look;
    const auto plainColor = test::pixelOf(shown, layout.line + 2, layout.line + 2) & 0xFFFFFF;
    CHECK(plainColor == (std::uint32_t{look.windows.menu.red} << 16 | std::uint32_t{look.windows.menu.green} << 8 | look.windows.menu.blue));
    CHECK((test::pixelOf(shown, 0, 0) & 0xFFFFFF) != plainColor);
    int inWords = 0;
    for (int y = layout.words.top; y < layout.words.bottom; ++y) {
        for (int x = layout.words.left; x < layout.words.right; ++x) {
            inWords += (test::pixelOf(shown, x, y) & 0xFFFFFF) != plainColor ? 1 : 0;
        }
    }
    CHECK(inWords > 200);

    // It goes as soon as somebody uses the pin, whatever they do with it.
    for (const UINT use : {WM_LBUTTONDOWN, WM_MOUSEWHEEL, WM_KEYDOWN, WM_CONTEXTMENU}) {
        window = pin(tested);
        CHECK(isThere(tested));
        SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(20, 20));
        test::handleMessages();
        CHECK(isThere(tested));
        SendMessageW(window, use, use == WM_KEYDOWN ? VK_LEFT : 0, MAKELPARAM(20, 20));
        SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(20, 20));
        CHECK(test::waitFor([&] { return !isThere(tested); }, test::handleMessages));
    }
    (void)pin(tested);
    tested.pins.rest(Pins::Rest::Choosing, true);  // it would lie over what is to be snipped
    CHECK(!tested.pins.hint());
    tested.pins.rest(Pins::Rest::Choosing, false);
    CHECK(!tested.pins.hint());
    (void)pin(tested);
    tested.pins.close(White);
    CHECK(!tested.pins.hint());
    (void)pin(tested);
    tested.pins.closeAll();
    CHECK(!tested.pins.hint());

    Tested still(false);  // Windows is set to move nothing
    window = pin(still);
    BYTE now = 0;
    CHECK(GetLayeredWindowAttributes(still.pins.hint()->window(), nullptr, &now, nullptr) && now == 255);
    SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(400, 260));
    CHECK(!isThere(still));
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    {
        const test::OwnFolder folder;
        playsUntilItIsClicked(folder);
        staysStillIfWindowsDoes(folder);
        showsNoLineThroughIt();
        saysWhatItCosts(folder);
        leavesLikeAWindow();
        leavesFromHowItLooks();
        explainsTheFirstOne();
        saysHowSoonItLeaves();
    }
    return test::checkResult();
}
