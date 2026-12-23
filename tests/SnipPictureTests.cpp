#include "Check.h"
#include "view/SnipPicture.h"

using namespace snip;
using namespace snip::view;
using capture::Loss;
using capture::ScreenPicture;

namespace {

struct Tested {
    std::shared_ptr<const ScreenPicture> show() {
        auto next = std::make_shared<const ScreenPicture>();
        const capture::Pointer pointer{};
        picture.take({.picture = next, .pictureChanged = true, .pointer = pointer});
        return next;
    }
    int ready = 0;
    SnipPicture picture{[this] { ++ready; }};
};

void takesTheNewestFromBefore() {
    Tested tested;
    (void)tested.show();
    const auto newest = tested.show();
    CHECK(tested.ready == 0 && !tested.picture.picture());  // S may never come
    tested.picture.fix();
    CHECK(tested.ready == 1 && tested.picture.picture() == newest);
    (void)tested.show();  // what happens now is no longer in it
    tested.picture.fix();
    tested.picture.lost(Loss::Screen);
    CHECK(tested.ready == 1 && tested.picture.picture() == newest);
}

void waitsForTheFirstAfter() {
    Tested tested;
    tested.picture.fix();
    CHECK(tested.ready == 0 && !tested.picture.picture());
    const auto first = tested.show();
    (void)tested.show();
    CHECK(tested.ready == 1 && tested.picture.picture() == first);
}

void dropsWhatIsOutOfDate() {
    Tested tested;
    (void)tested.show();
    tested.picture.lost(Loss::Screen);
    tested.picture.fix();
    CHECK(tested.ready == 0);
    const auto next = tested.show();
    CHECK(tested.ready == 1 && tested.picture.picture() == next);
}

}  // namespace

int main() {
    takesTheNewestFromBefore();
    waitsForTheFirstAfter();
    dropsWhatIsOutOfDate();
    return snip::test::checkResult();
}
