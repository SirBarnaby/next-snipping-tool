#include "Check.h"
#include "core/Choosing.h"
#include "core/Freeform.h"
#include "core/Panel.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace snip;
using Act = KeyAction::Kind;
using State = Choosing::State;

namespace {

const Rect Main{0, 0, 1920, 1080};
const Rect Left{-1280, 200, 0, 1224};  // a smaller screen to the left, further down

Choosing open(SnipKind kind, std::vector<Rect> screens = {Main}, std::vector<SnipWindow> windows = {}) {
    return Choosing(kind, std::move(screens), std::move(windows), {500, 500});
}

void drag(Choosing& choosing, Point from, Point to) {
    choosing.moveTo(from);
    choosing.press();
    choosing.moveTo(to);
}

void snipsWhatWasDragged() {
    for (const auto& [from, to] : {std::pair{Point{100, 50}, Point{500, 450}}, {{500, 450}, {100, 50}}, {{100, 450}, {500, 50}}}) {
        Choosing choosing = open(SnipKind::Rectangle);
        CHECK(!choosing.area() && !choosing.isDrawing());
        drag(choosing, from, to);
        CHECK(choosing.isDrawing() && choosing.area() == (Rect{100, 50, 500, 450}));  // 400 x 400
        CHECK(choosing.state() == State::Open);
        choosing.release();
        CHECK(choosing.state() == State::Done && choosing.area() == (Rect{100, 50, 500, 450}));
    }
}

void reachesTheLastPixel() {
    Choosing choosing = open(SnipKind::Rectangle);
    drag(choosing, {0, 0}, {5000, 5000});  // as far as the pointer goes
    choosing.release();
    CHECK(choosing.area() == Main);
    Choosing back = open(SnipKind::Rectangle);
    drag(back, {1919, 1079}, {-50, -50});
    CHECK(back.area() == Main);
    Choosing inside = open(SnipKind::Rectangle);
    drag(inside, {0, 0}, {1918, 1078});
    CHECK(inside.area() == (Rect{0, 0, 1918, 1078}));
}

void leavesOnAClick() {
    Choosing click = open(SnipKind::Rectangle);
    drag(click, {100, 100}, {100, 100});
    click.release();
    CHECK(click.state() == State::Closed);
    Choosing line = open(SnipKind::Rectangle);  // as wide as nothing
    drag(line, {100, 100}, {100, 300});
    line.release();
    CHECK(line.state() == State::Closed);
    Choosing right = open(SnipKind::Rectangle);
    drag(right, {100, 100}, {200, 200});
    right.leave();
    CHECK(right.state() == State::Closed);
    right.press();
    right.release();
    CHECK(right.state() == State::Closed);  // and stays so
}

void spansScreens() {
    Choosing choosing = open(SnipKind::Rectangle, {Main, Left});
    drag(choosing, {-300, 400}, {300, 700});
    CHECK(choosing.area() == (Rect{-300, 400, 300, 700}));
    choosing.moveTo({-300, 100});  // no screen shows this place, so it goes to the nearest that does
    CHECK(choosing.pointer().y == 200 || choosing.pointer().x == 0);
    Choosing full = open(SnipKind::FullScreen, {Main, Left});
    full.moveTo({-5, 900});
    CHECK(full.area() == Left);
    full.press();
    full.release();
    CHECK(full.state() == State::Done && full.area() == Left);
}

void findsTheWindowInFront() {
    const std::vector<SnipWindow> windows{{{100, 100, 400, 400}}, {{300, 300, 900, 900}}, {{-50, -50, 2000, 2000}}};
    Choosing choosing = open(SnipKind::Window, {Main}, windows);
    choosing.moveTo({350, 350});
    CHECK(choosing.area() == windows[0].area);
    choosing.moveTo({500, 500});
    CHECK(choosing.area() == windows[1].area);
    choosing.moveTo({1500, 1000});
    CHECK(choosing.area() == Main);  // what hangs over the edge can't be snipped
    choosing.act(Act::Choose, false);
    CHECK(choosing.state() == State::Done);
    Choosing desktop = open(SnipKind::Window);
    CHECK(desktop.area() == Main);
}

void worksByKeyboardAlone() {
    Choosing choosing = open(SnipKind::Rectangle);
    choosing.act(Act::Choose, false);
    for (int i = 0; i < 5; ++i) {
        CHECK(choosing.act(Act::Right, false));
        choosing.act(Act::Down, false);
    }
    CHECK(choosing.area() == (Rect{500, 500, 505, 505}));
    choosing.act(Act::Right, false);
    int presses = 0;
    for (; choosing.pointer().x < 1919; ++presses) {
        choosing.act(Act::Right, true);  // held down
    }
    CHECK(presses > 20 && presses < 90);  // two or three seconds to the edge of the screen
    choosing.act(Act::Left, false);
    CHECK(choosing.pointer().x == 1918);  // exact again
    choosing.act(Act::Choose, false);
    CHECK(choosing.state() == State::Done);
    Choosing leaving = open(SnipKind::Rectangle);
    leaving.act(Act::Close, false);
    CHECK(leaving.state() == State::Closed);
}

void changesItsMind() {
    Choosing choosing = open(SnipKind::Rectangle);
    drag(choosing, {100, 100}, {300, 300});
    choosing.setKind(SnipKind::Freeform);
    CHECK(!choosing.isDrawing() && !choosing.area() && choosing.state() == State::Open);
    drag(choosing, {100, 100}, {200, 100});
    CHECK(!choosing.area());  // two places make no shape
    choosing.moveTo({200, 100});  // the same place again says nothing new
    CHECK(choosing.line().size() == 2);
    choosing.moveTo({150, 200});
    CHECK(choosing.area() == (Rect{100, 100, 201, 201}));
}

Image white(std::uint32_t width, std::uint32_t height) {
    Image image(width, height);
    std::ranges::fill(image.pixels(), std::byte{0xFF});
    return image;
}

double alphaSum(const Image& image) {
    double sum = 0;
    for (std::size_t i = 3; i < image.pixels().size(); i += 4) {
        sum += std::to_integer<int>(image.pixels()[i]) / 255.0;
    }
    return sum;
}

void takesTheLastOneAgain() {
    const std::vector<Rect> screens{{0, 0, 1920, 1080}, {1920, 0, 3200, 1024}};
    const auto again = [&](const TakenArea& last) {
        Choosing choosing(SnipKind::Window, screens, {}, {5, 5});
        choosing.takeAgain(last);
        return choosing;
    };
    const Choosing plain = again({{100, 200, 300, 260}, {}});
    CHECK(plain.state() == State::Done && plain.kind() == SnipKind::Rectangle && (plain.area() == Rect{100, 200, 300, 260}));
    const std::vector<Point> line{{10, 10}, {60, 10}, {60, 40}};
    const Choosing shape = again({{10, 10, 61, 41}, line});
    CHECK(shape.kind() == SnipKind::Freeform && std::ranges::equal(shape.line(), line) && (shape.area() == Rect{10, 10, 61, 41}));
    CHECK((again({{1800, 100, 2000, 200}, {}}).area() == Rect{1800, 100, 2000, 200}));  // over both screens
    // A screen has gone since, or is smaller now.
    const Choosing cut = again({{3000, 900, 3400, 1100}, line});
    CHECK((cut.area() == Rect{3000, 900, 3200, 1024}) && cut.kind() == SnipKind::Rectangle && cut.line().empty());
    CHECK(again({{5000, 0, 5100, 100}, {}}).state() == State::Open && again({}).state() == State::Open);
}

void cutsOutAShape() {
    // A square, and then a circle on a desktop with negative coordinates.
    const Rect area{10, 10, 31, 31};
    const std::vector<Point> square{{10, 10}, {30, 10}, {30, 30}, {10, 30}};
    const Image cut = cutOut(white(21, 21), area, square);
    CHECK(std::abs(alphaSum(cut) - 20 * 20) < 0.5);
    CHECK(std::to_integer<int>(cut.row(10)[10 * 4 + 3]) == 255);

    std::vector<Point> circle;
    for (int i = 0; i < 360; ++i) {
        const double angle = i * 3.14159265 / 180;
        circle.push_back({static_cast<int>(std::lround(-500 + 200 * std::cos(angle))), static_cast<int>(std::lround(200 * std::sin(angle)))});
    }
    const Rect around{-700, -200, -299, 201};
    const Image round = cutOut(white(401, 401), around, circle);
    CHECK(std::abs(alphaSum(round) / (3.14159265 * 200 * 200) - 1) < 0.01);
    CHECK(round.pixels()[0] == std::byte{0} && round.pixels()[3] == std::byte{0});  // nothing of it stays in the file
    CHECK(std::to_integer<int>(round.row(200)[200 * 4 + 3]) == 255);
    std::size_t between = 0;
    for (std::size_t i = 3; i < round.pixels().size(); i += 4) {
        const int alpha = std::to_integer<int>(round.pixels()[i]);
        between += alpha > 0 && alpha < 255 ? 1 : 0;
    }
    CHECK(between > 600);  // a smooth edge

    // A line that crosses itself leaves a hole nowhere and an end nowhere.
    const std::vector<Point> eight{{10, 10}, {30, 30}, {30, 10}, {10, 30}};
    CHECK(std::abs(alphaSum(cutOut(white(21, 21), area, eight)) - 200) < 3);
    CHECK(alphaSum(cutOut(white(21, 21), area, std::vector<Point>{})) == 0);
}

void cutsQuickly() {
    std::vector<Point> scribble;
    for (int i = 0; i < 3000; ++i) {
        const double angle = i * 2 * 3.14159265 / 3000;
        const double radius = 0.8 + 0.2 * std::sin(angle * 40);
        scribble.push_back({static_cast<int>(960 + 950 * radius * std::cos(angle)), static_cast<int>(540 + 530 * radius * std::sin(angle))});
    }
    const Image screen = white(1920, 1080);
    const auto start = std::chrono::steady_clock::now();
    const Image cut = cutOut(screen, Main, scribble);
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
    std::printf("cutting out most of a full screen: %.1f ms\n", took.count());
    CHECK(alphaSum(cut) > 500'000);
}

void looksAtPixels() {
    Image picture(4, 3);
    auto* const pixels = reinterpret_cast<std::uint32_t*>(picture.pixels().data());
    for (std::uint32_t i = 0; i < 12; ++i) {
        pixels[i] = 0xFF000000 | i;
    }
    std::array<std::uint32_t, 9> colors{};
    colorsAround(picture, {1, 1}, 3, colors);
    CHECK((colors == std::array<std::uint32_t, 9>{0, 1, 2, 4, 5, 6, 8, 9, 10}));
    colorsAround(picture, {3, 2}, 3, colors);  // in the corner
    CHECK((colors == std::array<std::uint32_t, 9>{6, 7, 0, 10, 11, 0, 0, 0, 0}));
}

void thePanelKeepsOutOfTheWay() {
    CHECK((placePanel(Main, {500, 500}, 170, 200, {20, 20}) == Rect{520, 520, 690, 720}));
    CHECK((placePanel(Main, {1900, 1060}, 170, 200, {20, 20}) == Rect{1710, 840, 1880, 1040}));
    for (int x = -1280; x < 1920; x += 7) {
        for (int y = 0; y < 1080; y += 7) {
            const Point pointer{x, y};
            const Rect screen = x < 0 ? Left : Main;
            if (!screen.contains(pointer)) {
                continue;
            }
            for (const Rect& panel : {placePanel(screen, pointer, 170, 200, {20, 20}), placePanelInCorner(screen, pointer, 170, 200, 16)}) {
                CHECK(!panel.contains(pointer) && panel.intersected(screen) == panel);
            }
        }
    }
}

}  // namespace

int main() {
    snipsWhatWasDragged();
    reachesTheLastPixel();
    leavesOnAClick();
    spansScreens();
    findsTheWindowInFront();
    worksByKeyboardAlone();
    changesItsMind();
    takesTheLastOneAgain();
    cutsOutAShape();
    cutsQuickly();
    looksAtPixels();
    thePanelKeepsOutOfTheWay();
    return snip::test::checkResult();
}
