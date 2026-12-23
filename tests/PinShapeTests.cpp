#include "Check.h"
#include "core/PinShape.h"
#include "core/PreviewMenu.h"

#include <vector>

using namespace snip;

namespace {

constexpr Rect Snipped{300, 200, 700, 500};
const std::vector<Rect> Screens{{0, 0, 1920, 1080}, {1920, 200, 3200, 924}};

void startsWhereItWasSnipped() {
    const PinShape pin(Snipped);
    CHECK(pin.area() == Snipped && pin.opacity() == 100 && pin.isRealSize());
}

void zoomsAroundThePointer() {
    PinShape pin(Snipped);
    pin.zoomBy(1, {300, 200});  // its corner
    CHECK((pin.area() == Rect{300, 200, 740, 530}) && !pin.isRealSize());
    pin.zoomBy(-1, {300, 200});
    CHECK(pin.area() == Snipped && pin.isRealSize());
    // In and out many times, anywhere, without creeping away
    for (int i = 0; i < 200; ++i) {
        pin.zoomBy(3, {513, 391});
        pin.zoomBy(-7, {513, 391});
        pin.zoomBy(4, {513, 391});
    }
    CHECK(pin.area() == Snipped);
    pin.zoomBy(-5, {700, 500});
    CHECK(pin.area().right == 700 && pin.area().bottom == 500);
    pin.toRealSize({700, 500});
    CHECK(pin.area() == Snipped);
}

void neverGetsLost() {
    PinShape pin(Snipped);
    pin.zoomBy(-1000, {500, 350});
    CHECK(pin.area().width() >= 24 && pin.area().height() >= 15);
    pin.zoomBy(1000, {500, 350});
    CHECK(pin.area().width() <= 16000 && pin.area().width() > 4000);
    CHECK(static_cast<double>(pin.area().width()) * pin.area().height() <= 33e6);
    pin.fadeBy(-50);
    CHECK(pin.opacity() == PinShape::LeastOpacity);
    pin.fadeBy(2);
    CHECK(pin.opacity() == 40);
    pin.fadeBy(50);
    CHECK(pin.opacity() == 100);

    PinShape moved(Snipped);
    moved.moveTo({5000, 5000});
    moved.keepOn(Screens);
    CHECK(moved.area().left == 3200 - 32 && moved.area().top == 924 - 32);
    moved.moveTo({-5000, 300});
    moved.keepOn(Screens);
    CHECK(moved.area().right == 32 && moved.area().top == 300);
    const Rect before = moved.area();
    moved.keepOn(Screens);
    CHECK(moved.area() == before);
    moved.moveTo({1800, 900});  // over the edge between both, partly below the second
    moved.keepOn(Screens);
    CHECK((moved.area() == Rect{1800, 900, 2200, 1200}));
    moved.keepOn({});  // no screen at all, as for a moment when one is changed
    CHECK((moved.area() == Rect{1800, 900, 2200, 1200}));

    PinShape tiny({10, 10, 13, 12});
    tiny.zoomBy(-3, {10, 10});
    CHECK(tiny.isRealSize());
    tiny.zoomBy(5, {10, 10});
    CHECK(tiny.area().width() == 5);
}

void takesAnotherPicture() {
    PinShape pin(Snipped);
    pin.zoomBy(2, {300, 200});
    pin.resize(100, 50);  // cropped
    CHECK((pin.area() == Rect{300, 200, 421, 261}));  // 1.21 times
}

void offersWhatMakesSense() {
    using What = PinItem::Do;
    const auto kinds = [](const std::vector<PinItem>& items) {
        std::vector<What> result;
        for (const PinItem& item : items) {
            result.push_back(item.what);
        }
        return result;
    };
    CHECK((kinds(pinMenu({})) == std::vector{What::Copy, What::Draw, What::Close}));
    CHECK((kinds(pinMenu({.isPlaying = {}, .isActualSize = false, .pins = 3})) ==
           std::vector{What::Copy, What::Draw, What::ActualSize, What::Close, What::CloseAll}));
    CHECK((kinds(pinMenu({.isPlaying = true})) == std::vector{What::Pause, What::Copy, What::Close}));
    CHECK((kinds(pinMenu({.isPlaying = false, .canEdit = true, .isActualSize = false})) ==
           std::vector{What::Play, What::Copy, What::Edit, What::ActualSize, What::Close}));
    CHECK(!pinMenu({})[0].startsGroup && pinMenu({})[2].startsGroup);
}

}  // namespace

int main() {
    startsWhereItWasSnipped();
    zoomsAroundThePointer();
    neverGetsLost();
    takesAnotherPicture();
    offersWhatMakesSense();
    return snip::test::checkResult();
}
