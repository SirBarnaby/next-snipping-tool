// The window that turns the card while it is pressed. It never reaches the screen here.

#include "Check.h"
#include "OnWindows.h"
#include "Printed.h"
#include "ui/SwayWindow.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::ui;
using namespace std::chrono_literals;

namespace {

// As large as the notification of Windows' own that was filmed
constexpr int Width = 364;
constexpr int Height = 270;
constexpr Rect Place{4000, 100, 4000 + Width, 100 + Height};  // where no screen is

void handleMessages(std::chrono::milliseconds time) {
    const auto end = std::chrono::steady_clock::now() + time;
    do {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    } while (std::chrono::steady_clock::now() < end);
}

SwayWindow::Card card(std::byte light = std::byte{0xFF}) {
    Image picture(Width, Height);
    std::ranges::fill(picture.pixels(), light);
    return {.picture = std::move(picture), .place = Place, .dpi = 96};
}

struct Tested {
    Tested() { sway.getReady(); }

    std::vector<std::string> heard;
    SwayWindow sway{[this](bool isSeen) { heard.emplace_back(isSeen ? "card" : "no card"); }, true};
};

// How bright it is there, from 0 to 1, where `x` and `y` are from the corner of the card as it lay.
double lightAt(const Image& image, int x, int y) {
    const int room = (static_cast<int>(image.width()) - Width) / 2;
    return (test::pixelOf(image, x + room, y + room) & 0xFF) / 255.0;
}

// Where the edge of the card is on the way from outside to inside, to a part of a pixel.
struct Edges {
    explicit Edges(const Image& image) {
        const auto sum = [&](auto at) {
            double outside = 0;
            for (int i = -10; i < 30; ++i) {
                outside += 1 - at(i);
            }
            return outside - 10;
        };
        topLeft = sum([&](int i) { return lightAt(image, 60, i); });
        topRight = sum([&](int i) { return lightAt(image, Width - 60, i); });
        leftTop = sum([&](int i) { return lightAt(image, i, 60); });
        leftBottom = sum([&](int i) { return lightAt(image, i, Height - 60); });
        rightTop = -sum([&](int i) { return lightAt(image, Width - 1 - i, 60); });
        rightBottom = -sum([&](int i) { return lightAt(image, Width - 1 - i, Height - 60); });
        bottomLeft = -sum([&](int i) { return lightAt(image, 60, Height - 1 - i); });
        bottomRight = -sum([&](int i) { return lightAt(image, Width - 60, Height - 1 - i); });
    }
    // Each is how far that edge has moved, to the right or down.
    double topLeft, topRight, leftTop, leftBottom, rightTop, rightBottom, bottomLeft, bottomRight;
};

bool isNear(double a, double b, double by = 0.6) {
    return std::abs(a - b) <= by;
}

void liesOverTheCardAtFirst() {
    Tested tested;
    tested.sway.press(card(), {Width / 2, Height / 2});
    CHECK(tested.sway.isShown());
    if (!tested.sway.isShown()) {
        return;
    }
    RECT place{};
    GetWindowRect(tested.sway.window(), &place);
    const int room = Place.left - place.left;
    CHECK(room > 0 && place.top == Place.top - room && place.right == Place.right + room && place.bottom == Place.bottom + room);
    CHECK(SendMessageW(tested.sway.window(), WM_NCHITTEST, 0, 0) == HTTRANSPARENT);  // the card is what is clicked
    CHECK(tested.heard.empty());  // not before it is certain that this one is to be seen
    handleMessages(100ms);
    CHECK((tested.heard == std::vector<std::string>{"no card"}));
}

// The numbers are from the film of Windows' own.
void turnsAsWindowsDoes() {
    Tested tested;
    tested.sway.press(card(), {20, 20});
    handleMessages(400ms);
    const Edges at(test::printed(tested.sway.window()));
    std::printf("top %.2f %.2f, left %.2f %.2f, right %.2f %.2f, bottom %.2f %.2f\n", at.topLeft, at.topRight, at.leftTop, at.leftBottom, at.rightTop,
                at.rightBottom, at.bottomLeft, at.bottomRight);
    const auto between = [](double a, double b, double part) { return a + (b - a) * part; };
    constexpr double Down = 60.0 / Height;
    constexpr double Across = 60.0 / Width;
    CHECK(isNear(at.leftTop, between(9.68, -1.65, Down)) && isNear(at.leftBottom, between(9.68, -1.65, 1 - Down)));
    CHECK(isNear(at.rightTop, between(1.03, 4.43, Down)) && isNear(at.rightBottom, between(1.03, 4.43, 1 - Down)));
    CHECK(isNear(at.topLeft, between(6.58, 1.72, Across)) && isNear(at.topRight, between(6.58, 1.72, 1 - Across)));
    CHECK(isNear(at.bottomLeft, between(-1.26, 4.02, Across)) && isNear(at.bottomRight, between(-1.26, 4.02, 1 - Across)));
}

// What the person waits for with the button held down
void saysHowQuickItIs() {
    Tested tested;
    handleMessages(300ms);
    for (int i = 0; i < 3; ++i) {
        const auto start = std::chrono::steady_clock::now();
        tested.sway.press(card(), {20, 20});
        std::printf("answers a press after %.1f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        handleMessages(250ms);
        tested.sway.letGo();
        handleMessages(400ms);
        CHECK(!tested.sway.isShown());
    }
}

void comesBack() {
    Tested tested;
    tested.sway.press(card(), {Width - 20, 20});
    handleMessages(300ms);
    tested.sway.setPicture(card(std::byte{0x80}).picture);  // a GIF goes on meanwhile
    handleMessages(50ms);
    CHECK(isNear(lightAt(test::printed(tested.sway.window()), Width / 2, Height / 2), 0x80 / 255.0, 0.02));
    tested.sway.moveTo(Place.moved(50, 0));
    RECT place{};
    GetWindowRect(tested.sway.window(), &place);
    CHECK((place.left + place.right) / 2 == Place.left + 50 + Width / 2);
    tested.sway.letGo();
    CHECK(tested.sway.isShown());
    handleMessages(500ms);
    CHECK(!tested.sway.isShown());
    CHECK((tested.heard == std::vector<std::string>{"no card", "card"}));

    // Again while it is still on its way back
    tested.heard.clear();
    tested.sway.press(card(), {20, 20});
    handleMessages(300ms);
    tested.sway.letGo();
    handleMessages(100ms);
    tested.sway.press(card(), {20, 20});
    handleMessages(600ms);
    CHECK(tested.sway.isShown() && tested.heard.back() == "no card");
    tested.sway.end();
    CHECK(!tested.sway.isShown() && tested.heard.back() == "card");
}

void leaves() {
    Tested tested;
    tested.sway.leave(card());  // by a key, without a press before
    CHECK(tested.sway.isLeaving());
    handleMessages(150ms);
    const Image soon = test::printed(tested.sway.window());
    CHECK(lightAt(soon, 5, 5) == 0 && lightAt(soon, Width / 2, Height / 2) > 0.5);  // smaller already
    handleMessages(400ms);
    CHECK(!tested.sway.isShown() && (tested.heard == std::vector<std::string>{"no card"}));

    // Clicks go to whatever lies there as soon as the card is gone, which may be a window of another program.
    tested.sway.leave(card());
    const auto letsThrough = [&] { return (GetWindowLongPtrW(tested.sway.window(), GWL_EXSTYLE) & (WS_EX_TRANSPARENT | WS_EX_LAYERED)) == (WS_EX_TRANSPARENT | WS_EX_LAYERED); };
    CHECK(!letsThrough());
    tested.heard.clear();
    CHECK(test::waitFor([&] { return !tested.heard.empty(); }, test::handleMessages) && letsThrough());
    handleMessages(500ms);

    // Something ends it before the card is gone, and then the card has to hear of that.
    tested.heard.clear();
    tested.sway.leave(card());
    tested.sway.end();
    CHECK(!tested.sway.isShown() && (tested.heard == std::vector<std::string>{"card"}));

    // After a press that is still being answered
    tested.sway.getReady();
    handleMessages(100ms);
    tested.heard.clear();
    tested.sway.press(card(), {20, 20});
    handleMessages(150ms);
    tested.sway.letGo();
    tested.sway.leave(card());
    CHECK((tested.heard == std::vector<std::string>{"no card", "no card"}));
    handleMessages(500ms);
    CHECK(!tested.sway.isShown() && tested.heard.back() == "no card");
}

// There can be another screen beside it.
void endsWhereItsScreenDoes() {
    Tested tested;
    SwayWindow::Card one = card();
    one.edge = Place.right + 4;
    tested.sway.press(one, {Width / 2, Height / 2});
    const auto right = [&] {
        RECT place{};
        GetWindowRect(tested.sway.window(), &place);
        return static_cast<int>(place.right);
    };
    CHECK(right() == one.edge);
    tested.sway.moveTo(Place.moved(100, 0));
    CHECK(right() == one.edge);
    tested.sway.moveTo(Place.moved(1000, 0));  // all of it is beyond
    CHECK(tested.sway.isShown());
    tested.sway.moveTo(Place.moved(-100, 0));
    CHECK(right() > Place.right - 100 && right() < one.edge);
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    liesOverTheCardAtFirst();
    turnsAsWindowsDoes();
    saysHowQuickItIs();
    comesBack();
    leaves();
    endsWhereItsScreenDoes();
    return test::checkResult();
}
