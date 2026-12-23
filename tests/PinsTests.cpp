// GIFs in pins that never reach the screen. The mouse is a message to them alone.

#include "Check.h"
#include "OnWindows.h"
#include "Printed.h"
#include "app/Pins.h"
#include "recorder/RecordingFiles.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"
#include "win/Inbox.h"

#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <set>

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
                .copy = [](SnipNumber) {},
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
        saysWhatItCosts(folder);
    }
    return test::checkResult();
}
