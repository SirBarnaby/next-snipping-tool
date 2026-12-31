#include "Check.h"
#include "core/Rect.h"

using snip::Point;
using snip::Rect;

namespace {

void takesCornersInAnyOrder() {
    const Rect expected{100, 50, 500, 450};
    CHECK(Rect::between({100, 50}, {500, 450}) == expected);
    CHECK(Rect::between({500, 50}, {100, 450}) == expected);
    CHECK(Rect::between({500, 450}, {100, 50}) == expected);
    CHECK(expected.width() == 400);
    CHECK(expected.height() == 400);
}

void edgesBelongToOneArea() {
    // Two screens side by side, the left one at negative coordinates.
    const Rect left{-1920, 0, 0, 1080};
    const Rect right{0, 0, 1920, 1080};
    CHECK(left.contains({-1, 0}) && !right.contains({-1, 0}));
    CHECK(right.contains({0, 0}) && !left.contains({0, 0}));
    CHECK(!right.contains({1920, 0}) && !right.contains({0, 1080}));
    CHECK(left.intersected(right).empty());
}

void intersects() {
    const Rect screen{0, 0, 1920, 1080};
    CHECK((Rect{-50, 1000, 100, 1200}.intersected(screen) == Rect{0, 1000, 100, 1080}));
    CHECK((Rect{2000, 0, 2100, 50}.intersected(screen) == Rect{}));
}

void unites() {
    const Rect area{10, 10, 20, 20};
    CHECK((area.united({-5, 15, 12, 40}) == Rect{-5, 10, 20, 40}));
    CHECK(area.united({}) == area);
    CHECK(Rect{}.united(area) == area);
    CHECK((area.moved(-30, 5) == Rect{-20, 15, -10, 25}));
    CHECK((area.grown(3) == Rect{area.left - 3, area.top - 3, area.right + 3, area.bottom + 3}) && area.grown(3).grown(-3) == area);
}

void knowsWhenEmpty() {
    CHECK(Rect{}.empty());
    CHECK((Rect{10, 10, 10, 20}.empty()));
    CHECK((Rect{20, 10, 10, 20}.empty()));
    CHECK((!Rect{10, 10, 11, 11}.empty()));
}

}  // namespace

int main() {
    takesCornersInAnyOrder();
    edgesBelongToOneArea();
    intersects();
    unites();
    knowsWhenEmpty();
    return snip::test::checkResult();
}
