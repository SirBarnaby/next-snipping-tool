#include "Check.h"
#include "core/Hints.h"

#include <array>

using namespace snip;
using namespace std::chrono_literals;

namespace {

constexpr std::array All{Hint::Welcome, Hint::FirstSnip, Hint::Folder, Hint::FirstPin};

int wanted(const Hints& hints, const Settings& settings = {}) {
    int count = 0;
    for (const Hint each : All) {
        count += hints.wants(each, settings) ? 1 : 0;
    }
    return count;
}

void showsEachOnce() {
    Hints hints(0);
    CHECK(wanted(hints) == 4);
    hints.done(Hint::FirstSnip);
    hints.done(Hint::FirstSnip);
    CHECK(wanted(hints) == 3 && !hints.wants(Hint::FirstSnip, {}));
    CHECK(wanted(Hints(hints.seen())) == 3);  // also after the app was started again
}

void leavesAloneWhoKnowsTheApp() {
    Hints hints(std::nullopt);
    CHECK(wanted(hints) == 1 && hints.wants(Hint::Folder, {}));
    hints.startOver();  // it was removed and installed once more
    CHECK(wanted(hints) == 4);
}

void offMeansGone() {
    const Hints hints(0);
    Settings settings;
    applyLook(settings, Look::LikeWindows);
    CHECK(wanted(hints, settings) == 0);
    Settings off;
    off.hints = false;
    CHECK(wanted(hints, off) == 0);
}

void speaksOnlyOfWhatIsThere() {
    const Hints hints(0);
    Settings settings;
    settings.folderButton = false;
    CHECK(!hints.wants(Hint::Folder, settings));
    settings.previewPin = false;
    CHECK(!hints.wants(Hint::FirstSnip, settings) && hints.wants(Hint::FirstPin, settings));
    settings.takeKeys.isOn = false;
    CHECK(!hints.wants(Hint::Welcome, settings));
}

void comesBackIfAsked() {
    Hints hints(15);
    Settings off;
    off.hints = false;
    hints.settingsChanged({}, off);
    CHECK(wanted(hints) == 0);
    hints.settingsChanged(off, {});
    CHECK(wanted(hints) == 3 && !hints.wants(Hint::Welcome, {}));  // setup is over

    // Trying the look of Windows and leaving it again asks for nothing.
    Hints others(15);
    Settings like;
    applyLook(like, Look::LikeWindows);
    others.settingsChanged({}, like);
    others.settingsChanged(like, {});
    CHECK(wanted(others) == 0);
}

void givesUpOnSomeoneQuick() {
    Hints hints(0);
    hints.shown(Hint::Folder, false);
    hints.shown(Hint::Folder, false);
    CHECK(hints.wants(Hint::Folder, {}));
    hints.shown(Hint::Folder, false);
    CHECK(!hints.wants(Hint::Folder, {}));
    Hints read(0);
    read.shown(Hint::Folder, true);
    CHECK(!read.wants(Hint::Folder, {}));
}

void noticesASeries() {
    Hints hints(0);
    CHECK(!hints.seriesUntil());
    hints.snipTaken(10s);
    hints.snipTaken(40s);
    CHECK(!hints.seriesUntil());
    hints.snipTaken(100s);
    CHECK(hints.seriesUntil() == 220s);
    hints.snipTaken(400s);  // another day's work
    CHECK(!hints.seriesUntil());
    hints.snipTaken(401s);
    hints.snipTaken(402s);
    CHECK(hints.seriesUntil() == 522s);
}

}  // namespace

int main() {
    showsEachOnce();
    leavesAloneWhoKnowsTheApp();
    offMeansGone();
    speaksOnlyOfWhatIsThere();
    comesBackIfAsked();
    givesUpOnSomeoneQuick();
    noticesASeries();
    return snip::test::checkResult();
}
