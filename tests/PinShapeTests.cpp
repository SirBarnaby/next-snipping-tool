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

void comesToTheScreenThatIsLeft() {
    constexpr Rect First{0, 0, 1920, 1080};
    constexpr Rect Second{1920, 0, 4480, 1440};
    const Rect both[] = {First, Second};
    PinShape pin({2340, 330, 2740, 570});
    pin.follow(both, std::span(&First, 1));
    CHECK((pin.area() == Rect{1520, 330, 1920, 570}));  // as a whole, and no farther than it has to
    pin.follow(std::span(&First, 1), both);
    CHECK((pin.area() == Rect{2340, 330, 2740, 570}));  // and back
    pin.follow(both, both);
    CHECK((pin.area() == Rect{2340, 330, 2740, 570}));

    // Whoever moves it meanwhile wants it there.
    pin.follow(both, std::span(&First, 1));
    pin.moveBy(-10, 0);
    pin.follow(std::span(&First, 1), both);
    CHECK((pin.area() == Rect{1510, 330, 1910, 570}));

    // Below the end of the smaller screen, and larger than that
    PinShape low({3000, 1200, 3400, 1430});
    low.follow(both, std::span(&First, 1));
    CHECK((low.area() == Rect{1520, 850, 1920, 1080}));
    PinShape large({1920, 0, 4480, 1440});
    large.follow(both, std::span(&First, 1));
    CHECK(large.area().left == 0 && large.area().top == 0 && large.area().width() == 2560);
    large.follow(std::span(&First, 1), {});  // none at all for a moment
    large.follow(std::span(&First, 1), both);
    CHECK((large.area() == Rect{1920, 0, 4480, 1440}));

    // One that somebody has put over the edge stays, whatever else happens elsewhere.
    PinShape edge({-300, 100, 100, 300});
    edge.follow(both, std::span(&First, 1));
    CHECK((edge.area() == Rect{-300, 100, 100, 300}));
    // The same screen with fewer pixels
    constexpr Rect Smaller{0, 0, 1280, 720};
    PinShape corner({1500, 800, 1900, 1040});
    corner.follow(std::span(&First, 1), std::span(&Smaller, 1));
    CHECK((corner.area() == Rect{880, 480, 1280, 720}));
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
            if (!item.isInside) {
                result.push_back(item.what);
            }
        }
        return result;
    };
    CHECK((kinds(pinMenu({})) == std::vector{What::Copy, What::Draw, What::Border, What::Shadow, What::Close}));
    CHECK((kinds(pinMenu({.isPlaying = {}, .isActualSize = false, .pins = 3})) ==
           std::vector{What::Copy, What::Draw, What::ActualSize, What::Border, What::Shadow, What::Close, What::CloseAll}));
    CHECK((kinds(pinMenu({.isPlaying = true})) == std::vector{What::Pause, What::Copy, What::Border, What::Shadow, What::Close}));
    CHECK((kinds(pinMenu({.isPlaying = false, .canEdit = true, .isActualSize = false})) ==
           std::vector{What::Play, What::Copy, What::Edit, What::ActualSize, What::Border, What::Shadow, What::Close}));
    CHECK(!pinMenu({})[0].startsGroup && pinMenu({})[2].startsGroup && pinMenu({}).back().startsGroup);

    // What is around all pins, and how it is now
    const auto items = pinMenu({.frame = {.border = 2, .hasShadow = false}});
    CHECK(items[2].words == L"Border" && !items[2].isInside && !items[2].isChosen && items[3].words == L"None" && items[3].isInside);
    CHECK(items[5].words == L"Medium" && items[5].number == 2 && items[5].isChosen && !items[4].isChosen && items[6].words == L"Thick");
    CHECK(items[7].what == What::Shadow && !items[7].isChosen && !items[7].isInside && !items[7].startsGroup);
    const auto freeform = pinMenu({.canHaveBorder = false});
    CHECK((kinds(freeform) == std::vector{What::Copy, What::Draw, What::Shadow, What::Close}) && freeform[2].isChosen && freeform[2].startsGroup);
}

}  // namespace

int main() {
    startsWhereItWasSnipped();
    zoomsAroundThePointer();
    neverGetsLost();
    comesToTheScreenThatIsLeft();
    takesAnotherPicture();
    offersWhatMakesSense();
    return snip::test::checkResult();
}
