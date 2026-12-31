#include "Check.h"
#include "recorder/BarControl.h"

#include <chrono>

using namespace std::chrono_literals;
using snip::recorder::BarControl;
using snip::recorder::Hundredths;

namespace {

constexpr BarControl::Time Start = 500s;

void staysBesideAnArea() {
    BarControl control(false, 1, Start);
    CHECK(control.isVisible(Start) && control.isVisible(Start + 1h));
    control.pause();
    CHECK(control.isVisible(Start + 2h));
}

void wakesWithEachSecondOfTheRecording() {
    BarControl control(false, 1, Start);
    CHECK(control.nextWake(Start, Hundredths{0}) == Start + 1s);
    CHECK(control.nextWake(Start + 340ms, Hundredths{34}) == Start + 1s);
    CHECK(control.nextWake(Start + 1s, Hundredths{100}) == Start + 2s);  // not at once again
    // After a pause the seconds of the recording are no longer those of the clock.
    CHECK(control.nextWake(Start + 7200ms, Hundredths{255}) == Start + 7650ms);
    control.pause();
    CHECK(!control.nextWake(Start + 8s, Hundredths{260}));
    control.resume();
    CHECK(control.nextWake(Start + 9s, Hundredths{260}) == Start + 9400ms);
}

void wakesAsOftenAsWanted() {
    BarControl quick(false, 10, Start);
    CHECK(quick.nextWake(Start, Hundredths{0}) == Start + 100ms);
    CHECK(quick.nextWake(Start + 340ms, Hundredths{34}) == Start + 400ms);
    CHECK(BarControl(false, 4, Start).nextWake(Start, Hundredths{30}) == Start + 200ms);
    CHECK(BarControl(false, 0, Start).nextWake(Start, Hundredths{0}) == Start + 1s);
    CHECK(BarControl(false, 1000, Start).nextWake(Start, Hundredths{0}) == Start + 50ms);
}

void goesAwayOnAFullScreen() {
    BarControl control(true, 1, Start);
    CHECK(control.isVisible(Start + 1999ms) && !control.isVisible(Start + 2s));
    CHECK(control.nextWake(Start + 1500ms, Hundredths{140}) == Start + 2s);   // to go
    CHECK(control.nextWake(Start + 2100ms, Hundredths{200}) == Start + 3100ms);  // windows are looked at each second

    control.pause();
    CHECK(control.isVisible(Start + 1h));
    control.point(true, Start + 1h);
    control.resume();
    CHECK(!control.isVisible(Start + 1h));
}

void comesBackToSaySomething() {
    BarControl control(true, 1, Start);
    control.sayCannotRecordWindow(true, Start + 10s);
    CHECK(control.cannotRecordWindow());
    CHECK(control.isVisible(Start + 14s) && !control.isVisible(Start + 15s));
    control.sayCannotRecordWindow(true, Start + 20s);  // still the same window
    CHECK(!control.isVisible(Start + 20s));
    control.sayCannotRecordWindow(false, Start + 21s);
    CHECK(!control.cannotRecordWindow() && !control.isVisible(Start + 21s));
    control.sayCannotRecordWindow(true, Start + 30s);  // another one
    CHECK(control.isVisible(Start + 31s));
}

void neverGoesUnderThePointer() {
    BarControl control(true, 1, Start);
    control.point(true, Start + 1s);
    CHECK(control.isVisible(Start + 1min));
    CHECK(control.nextWake(Start + 1500ms, Hundredths{140}) == Start + 2100ms);
    control.point(false, Start + 1min);
    CHECK(control.isVisible(Start + 1min + 1900ms) && !control.isVisible(Start + 1min + 2s));
    control.point(false, Start + 2min);  // it was never there
    CHECK(!control.isVisible(Start + 2min));
}

}  // namespace

int main() {
    staysBesideAnArea();
    wakesWithEachSecondOfTheRecording();
    wakesAsOftenAsWanted();
    goesAwayOnAFullScreen();
    comesBackToSaySomething();
    neverGoesUnderThePointer();
    return snip::test::checkResult();
}
