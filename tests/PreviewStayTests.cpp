#include "Check.h"
#include "core/PreviewStay.h"

using namespace snip;
using namespace std::chrono_literals;
using Kind = PreviewPress::Kind;

namespace {

void staysAndGoes() {
    PreviewStay stay;
    CHECK(!stay.isOpen() && !stay.isVisible() && !stay.left(0ms));
    stay.show(1000ms, 10s, false);
    CHECK(stay.isVisible() && stay.left(1000ms) == 10s && stay.left(4000ms) == 7s);
    CHECK(stay.left(11000ms) == 0ms && stay.left(99000ms) == 0ms);
    stay.show(5000ms, 10s, false);  // something new on it
    CHECK(stay.left(5000ms) == 10s);
    stay.close();
    CHECK(!stay.isOpen() && !stay.left(5000ms));
    stay.show(0ms, 10s, true);
    CHECK(stay.isVisible() && !stay.left(99999ms));  // a failure stays until it is closed
}

void standsStillWhenItShould() {
    PreviewStay stay;
    stay.show(0ms, 10s, false);
    stay.setPointedAt(4000ms, true);
    CHECK(!stay.left(9000ms) && stay.isVisible());
    stay.setPointedAt(60000ms, false);
    CHECK(stay.left(60000ms) == 6s);

    stay.setSnipping(61000ms, true);  // the next snip is chosen
    CHECK(!stay.isVisible() && stay.isOpen() && !stay.left(70000ms));
    stay.setAway(70000ms, true);  // and then the PC is locked
    stay.setSnipping(80000ms, false);
    CHECK(stay.isVisible() && !stay.left(90000ms));
    stay.setAway(90000ms, false);
    CHECK(stay.left(90000ms) == 5s);

    // What happened while the person was away starts its time when they are back.
    stay.setAway(91000ms, true);
    stay.show(95000ms, 10s, false);
    stay.setAway(500000ms, false);
    CHECK(stay.left(500000ms) == 10s && stay.left(503000ms) == 7s);
    stay.setAway(503000ms, false);  // told twice
    CHECK(stay.left(503000ms) == 7s);
}

void tellsAPressFromASwipe() {
    PreviewPress click({100, 100}, 4);
    CHECK(click.moveTo({103, 98}) == Kind::Click && click.offset() == 0);

    PreviewPress swipe({100, 100}, 4);
    CHECK(swipe.moveTo({110, 103}) == Kind::Swipe && swipe.offset() == 10 && !swipe.isFarEnough(276));
    CHECK(swipe.moveTo({195, 300}) == Kind::Swipe && swipe.isFarEnough(276));  // it stays one
    CHECK(swipe.moveTo({60, 100}) == Kind::Swipe && swipe.offset() == 0 && !swipe.isFarEnough(276));

    for (const Point to : {Point{90, 100}, Point{100, 80}, Point{100, 120}, Point{107, 107}}) {
        PreviewPress drag({100, 100}, 4);
        CHECK(drag.moveTo(to) == Kind::DragOut && drag.offset() == 0);
    }
}

void standsAtTheLowerRight() {
    CHECK((placePreview({0, 0, 1920, 1040}, 276, 300, 16) == Rect{1628, 724, 1904, 1024}));
    CHECK((placePreview({-1920, 40, 0, 1080}, 276, 300, 16) == Rect{-292, 764, -16, 1064}));  // taskbar on top
    CHECK((placePreview({0, 0, 800, 200}, 276, 300, 16) == Rect{508, 0, 784, 300}));

    // The bar of a recording, in its way and elsewhere
    CHECK((placePreview({0, 0, 1920, 1040}, 276, 300, 16, {1500, 980, 1900, 1030}) == Rect{1628, 664, 1904, 964}));
    CHECK((placePreview({0, 0, 1920, 1040}, 276, 300, 16, {900, 980, 1300, 1030}) == Rect{1628, 724, 1904, 1024}));
    CHECK((placePreview({0, 0, 1920, 1040}, 276, 300, 16, {1700, 200, 1900, 900}) == Rect{1408, 724, 1684, 1024}));  // no room above it
}

void stepsAside() {
    using namespace std::chrono_literals;
    PreviewStay stay;
    stay.show(0ms, 10000ms, false);
    stay.setAside(4000ms, true);
    CHECK(stay.isOpen() && !stay.isVisible() && !stay.left(60000ms));
    stay.setAside(70000ms, false);
    CHECK(stay.isVisible() && stay.left(70000ms) == 6000ms);
}

void leavesToTheRight() {
    using namespace std::chrono_literals;
    const auto at = [](PreviewStay::Time after) { return previewLeaving(1000ms, 1000ms + after, 300); };
    CHECK(at(0ms)->offset == 0 && at(0ms)->opacity == 255);
    int before = 0;
    for (int ms = 1; ms < 167; ++ms) {
        const auto now = at(PreviewStay::Time{ms});
        CHECK(now && now->offset >= before && now->offset < 300);
        before = now ? now->offset : before;
    }
    CHECK(before > 280 && !at(167ms) && !at(5000ms));
}

}  // namespace

int main() {
    staysAndGoes();
    standsStillWhenItShould();
    tellsAPressFromASwipe();
    standsAtTheLowerRight();
    stepsAside();
    leavesToTheRight();
    return snip::test::checkResult();
}
