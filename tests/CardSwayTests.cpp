#include "Check.h"
#include "core/CardSway.h"

#include <chrono>
#include <cmath>

using namespace snip;
using namespace std::chrono_literals;

namespace {

constexpr int Width = 364;
constexpr int Height = 260;
constexpr CardSway::Time Start{std::chrono::hours(1)};

bool isNear(double a, double b) {
    return std::abs(a - b) <= 1e-9;
}

CardPose pressedAt(Point at) {
    CardSway sway;
    sway.press(at, Width, Height, Start);
    return sway.pose(Start + 1s);
}

// Pressed at its upper left it lies just as Windows' own notification does, and elsewhere the pressed side goes back.
void givesWayWhereItIsPressed() {
    CHECK((pressedAt({20, 20}) == CardPose{.tilt = -9, .turn = 6}));
    CHECK((pressedAt({Width - 20, 20}) == CardPose{.tilt = -9, .turn = -6}));
    CHECK((pressedAt({20, Height - 20}) == CardPose{.tilt = 9, .turn = 6}));
    CHECK((pressedAt({Width - 20, Height - 20}) == CardPose{.tilt = 9, .turn = -6}));
    const CardPose left = pressedAt({20, Height / 2});
    CHECK(left.turn == 6 && left.tilt == 0 && left.scale == 1);
    // In the middle it doesn't turn, and yet it answers.
    CHECK((pressedAt({Width / 2, Height / 2}) == CardPose{.scale = 0.98}));
    // In between it goes from one to the other, without a jump.
    double before = 6;
    for (int x = 0; x <= Width; ++x) {
        const double turn = pressedAt({x, Height / 2}).turn;
        CHECK(turn <= before && before - turn < 0.1);
        before = turn;
    }
    CHECK((pressedAt({-500, 9000}) == CardPose{.tilt = 9, .turn = 6}));  // outside it counts as the edge
}

void comesBackFromWhereItIs() {
    CardSway sway;
    CHECK(sway.pose(Start) == CardPose{} && sway.left(Start) == 0ms);
    sway.press({0, 0}, Width, Height, Start);
    CHECK(sway.pose(Start) == CardPose{} && sway.left(Start) == 200ms);
    CHECK(isNear(sway.pose(Start + 100ms).tilt, -4.5) && isNear(sway.pose(Start + 100ms).turn, 3));
    // Let go before it has got there
    const CardMotion back = sway.letGo(Start + 150ms);
    CHECK(isNear(back.tilt.from, -6.75) && back.lasts() == 200ms);
    CHECK(isNear(sway.pose(Start + 250ms).tilt, -3.375) && sway.left(Start + 250ms) == 100ms);
    CHECK(sway.pose(Start + 350ms) == CardPose{} && sway.left(Start + 5s) == 0ms);
    // Pressed again on its way back
    sway.press({0, 0}, Width, Height, Start + 1s);
    sway.letGo(Start + 2s);
    CHECK(isNear(sway.press({Width, 0}, Width, Height, Start + 2100ms).turn.from, 3) && isNear(sway.pose(Start + 2200ms).turn, -1.5));
}

// A tap is over before anybody could see an answer to it.
void answersAQuickTap() {
    CardSway sway;
    sway.press({0, 0}, Width, Height, Start);
    CHECK(sway.letGo(Start + 20ms).lasts() == 300ms);
    CHECK(isNear(sway.pose(Start + 20ms).tilt, -0.9) && isNear(sway.pose(Start + 120ms).tilt, -5.4));
    CHECK(isNear(sway.pose(Start + 220ms).tilt, -2.7) && sway.pose(Start + 320ms) == CardPose{});
    // Once more would change nothing about where it goes.
    CHECK(sway.letGo(Start + 220ms).tilt.to() == 0 && isNear(sway.pose(Start + 320ms).tilt, -1.35));
}

void leavesAsWindowsDoes() {
    CardSway sway;
    sway.press({0, 0}, Width, Height, Start);
    sway.letGo(Start + 1s);
    const CardMotion leaves = sway.leave(Start + 1100ms);
    CHECK(leaves.lasts() == 300ms && isNear(leaves.tilt.from, -4.5) && leaves.tilt.to() == 0);
    // Small almost at once, and seen for most of the way
    const CardPose soon = sway.pose(Start + 1200ms);
    CHECK(soon.scale < 0.85 && soon.opacity > 0.9);
    const CardPose over = sway.pose(Start + 1400ms);
    CHECK(isNear(over.scale, 0.8) && isNear(over.opacity, 0) && over.tilt == 0);
}

}  // namespace

int main() {
    givesWayWhereItIsPressed();
    comesBackFromWhereItIs();
    answersAQuickTap();
    leavesAsWindowsDoes();
    return test::checkResult();
}
