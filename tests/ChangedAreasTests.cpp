#include "Check.h"
#include "core/ChangedAreas.h"

using snip::ChangedAreas;
using snip::Rect;

namespace {

void keepsWhatChanged() {
    ChangedAreas changed;
    CHECK(changed.areas().empty());
    CHECK(!changed.touch({0, 0, 1920, 1080}));

    changed.add(Rect{10, 10, 20, 20});
    changed.add(Rect{5, 5, 5, 30});  // empty, so nothing changed there
    CHECK(changed.areas().size() == 1);
    CHECK(changed.touch({19, 19, 40, 40}));
    CHECK(!changed.touch({20, 10, 40, 20}));

    changed.clear();
    CHECK(changed.areas().empty());
}

void neverLosesAnArea() {
    ChangedAreas changed;
    for (int i = 0; i < 1000; ++i) {
        const Rect area{i, i * 2, i + 1, i * 2 + 1};
        changed.add(area);
        CHECK(changed.areas().size() <= ChangedAreas::Most);
    }
    for (int i = 0; i < 1000; ++i) {
        CHECK(changed.touch({i, i * 2, i + 1, i * 2 + 1}));
    }
    CHECK(!changed.touch({1000, 0, 1001, 1080}));
}

}  // namespace

int main() {
    keepsWhatChanged();
    neverLosesAnArea();
    return snip::test::checkResult();
}
