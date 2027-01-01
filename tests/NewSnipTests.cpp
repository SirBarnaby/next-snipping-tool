#include "Check.h"
#include "draw/NewSnip.h"

#include <chrono>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::draw;
using What = link::Message::What;
using namespace std::chrono_literals;

namespace {

struct Tested {
    bool isThere = true;
    bool takes = true;
    bool isHidden = false;
    int asked = 0;
    int starts = 0;
    int returns = 0;
    int ends = 0;
    std::vector<std::wstring> files;  // that it was to open
    NewSnip snip{{.stepAside = [this](bool isToHide) { isHidden = isToHide; },
                  .comeBack =
                      [this](const NewSnip::Wanted&) {
                          isHidden = false;
                          ++returns;
                      },
                  .end = [this] { ++ends; },
                  .isAppThere = [this] { return isThere; },
                  .ask =
                      [this](const NewSnip::Wanted& wanted) {
                          asked += takes ? 1 : 0;
                          files.push_back(wanted.file.place);
                          return takes;
                      },
                  .startApp = [this] { ++starts; }}};
};

void waitsAndThenAsks() {
    Tested tested;
    CHECK(!tested.snip.goOn(0ms) && !tested.snip.isAway());
    tested.snip.begin({}, 3s, 1000ms);
    CHECK(tested.isHidden && tested.snip.isAway());
    CHECK(tested.snip.goOn(1000ms) == 4000ms && tested.snip.goOn(3999ms) == 4000ms && tested.asked == 0);
    CHECK(tested.snip.goOn(4000ms) && tested.asked == 1);
    CHECK(tested.snip.goOn(60s) && tested.asked == 1 && tested.isHidden);  // as long as the person needs
    CHECK(tested.snip.hear(What::SnipTaken) && tested.ends == 1 && tested.returns == 0 && !tested.snip.goOn(61s));
}

void comesBackWithoutASnip() {
    Tested tested;
    tested.snip.begin({}, 0ms, 0ms);
    CHECK(tested.snip.goOn(0ms) && tested.asked == 1);
    CHECK(!tested.snip.hear(What::GifSaved) && tested.isHidden);
    CHECK(tested.snip.hear(What::NoSnipTaken) && !tested.isHidden && tested.ends == 0 && !tested.snip.isAway());
    CHECK(tested.snip.hear(What::NoSnipTaken) && tested.returns == 1);  // said twice

    // And again. This time the app ends before anything is chosen.
    tested.snip.begin({}, 0ms, 10s);
    CHECK(tested.snip.goOn(10s) && tested.asked == 2);
    tested.isThere = false;
    CHECK(!tested.snip.goOn(11s) && !tested.isHidden && tested.returns == 2);
}

void startsTheAppIfItIsGone() {
    Tested tested;
    tested.isThere = false;
    tested.snip.begin({}, 0ms, 0ms);
    CHECK(tested.snip.goOn(0ms) && tested.snip.goOn(100ms) && tested.starts == 1 && tested.asked == 0);
    tested.isThere = true;
    tested.takes = false;  // it has only just begun
    CHECK(tested.snip.goOn(200ms) == 300ms);
    tested.takes = true;
    CHECK(tested.snip.goOn(300ms) && tested.asked == 1 && tested.starts == 1);

    Tested never;
    never.isThere = false;
    never.snip.begin({}, 0ms, 0ms);
    CHECK(never.snip.goOn(0ms) && never.snip.goOn(9s) && never.isHidden);
    CHECK(!never.snip.goOn(10s) && !never.isHidden && never.starts == 1 && !never.snip.isAway());
}

// By the card of its own snip, say. What the app says later isn't for it any more.
void staysOnceItWasBroughtBack() {
    Tested tested;
    tested.snip.begin({}, 0ms, 0ms);
    (void)tested.snip.goOn(0ms);
    tested.snip.forget();
    CHECK(tested.snip.hear(What::SnipTaken) && tested.ends == 0 && tested.returns == 0 && !tested.snip.goOn(1s));
}

// The window is to be seen until the one for the file is there.
void opensAFile() {
    Tested tested;
    tested.snip.begin({.what = What::OpenPicture, .file = {.place = L"D:\\Work\\b.jpg", .stamp = 5}}, 0ms, 0ms);
    CHECK(!tested.isHidden && tested.snip.isAway());
    CHECK(tested.snip.goOn(0ms) && tested.files == std::vector<std::wstring>{L"D:\\Work\\b.jpg"});
    CHECK(tested.snip.hear(What::NoSnipTaken) && tested.returns == 1 && tested.ends == 0);
}

}  // namespace

int main() {
    waitsAndThenAsks();
    comesBackWithoutASnip();
    startsTheAppIfItIsGone();
    staysOnceItWasBroughtBack();
    opensAFile();
    return snip::test::checkResult();
}
