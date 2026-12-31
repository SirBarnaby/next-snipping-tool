#include "Check.h"
#include "recorder/FrameClock.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <vector>

using namespace std::chrono_literals;
using snip::recorder::FrameClock;
using snip::recorder::Hundredths;
using snip::recorder::ShortestDelay;
using Time = FrameClock::Time;

namespace {

// A frame of the GIF, and the moment its picture belongs to.
struct Frame {
    Hundredths start;
    Time appeared;
};

struct Recording {
    std::vector<Frame> frames;
    Hundredths length;
};

// A screen where everything moves, so that every redraw shows a new picture.
Recording record(double screenRate, Hundredths step, Time length, Time lateness = 0ms) {
    const auto redraw = std::chrono::duration_cast<Time>(std::chrono::duration<double>(1 / screenRate));
    const Time start = 5s + 3141us;  // nothing lines up with the screen
    FrameClock clock(step, redraw, start);
    Recording recording;
    Time latest = -1s;
    int looks = 0;
    for (Time now = start; now < start + length; now = clock.nextLook(now)) {
        const Time looked = now + (++looks % 3 == 0 ? lateness : 0ms);
        const Time appeared = looked / redraw * redraw;
        if (appeared != latest) {
            recording.frames.push_back({clock.startFrame(looked, appeared), appeared - start});
            latest = appeared;
        }
    }
    recording.length = clock.lengthAt(start + length);
    return recording;
}

constexpr double ScreenRates[] = {60, 75, 144, 240, 1000};
constexpr Hundredths Steps[] = {Hundredths{2}, Hundredths{3}, Hundredths{5}, Hundredths{10}};

void givesTheSameGifOnEveryScreen() {
    for (const Hundredths step : Steps) {
        const auto expected = static_cast<std::ptrdiff_t>(Time{60s} / Time{step});
        for (const double rate : ScreenRates) {
            const Recording recording = record(rate, step, 60s);
            CHECK(recording.length == Hundredths{6000});
            CHECK(std::abs(std::ssize(recording.frames) - expected) <= 1);
        }
    }
}

void neverShowsAFrameTooShort() {
    for (const Hundredths step : Steps) {
        for (const double rate : ScreenRates) {
            for (const Time lateness : {Time{0ms}, Time{6ms}, Time{17ms}, Time{45ms}}) {
                const Recording recording = record(rate, step, 10s, lateness);
                for (std::size_t i = 1; i < recording.frames.size(); ++i) {
                    CHECK(recording.frames[i].start - recording.frames[i - 1].start >= ShortestDelay);
                }
                CHECK(recording.length - recording.frames.back().start >= ShortestDelay);
            }
        }
    }
}

// How far the frames are from the moments they show, apart from a delay that is always there.
void keepsMovementEven() {
    for (const Hundredths step : Steps) {
        for (const double rate : ScreenRates) {
            const Recording recording = record(rate, step, 20s);
            double sum = 0;
            double squares = 0;
            for (const Frame& frame : recording.frames) {
                const double late =
                    std::chrono::duration<double, std::milli>(frame.start - frame.appeared).count();
                sum += late;
                squares += late * late;
            }
            const auto count = static_cast<double>(recording.frames.size());
            const double variance = squares / count - (sum / count) * (sum / count);
            const double spread = std::sqrt(std::max(variance, 0.0));
            CHECK(spread <= 5);
        }
    }
}

constexpr Time ScreenOf60 = Time{1s} / 60;

void doesNotCountPauses() {
    FrameClock clock(Hundredths{5}, ScreenOf60, 100s);
    CHECK(clock.startFrame(100s, 99s) == Hundredths{0});
    CHECK(clock.startFrame(101s, 101s) == Hundredths{100});
    clock.pause(101s + 500ms);
    clock.pause(150s);  // already paused
    CHECK(clock.lengthAt(170s) == Hundredths{150});
    clock.resume(200s);
    clock.resume(201s);  // already going
    CHECK(clock.nextLook(200s) == 200s + 50ms);
    CHECK(clock.startFrame(200s, 180s) == Hundredths{150});
    CHECK(clock.startFrame(200s + 50ms, 200s + 50ms) == Hundredths{155});
    CHECK(clock.lengthAt(201s) == Hundredths{250});
}

void goesOnWithAnotherScreen() {
    FrameClock clock(Hundredths{5}, 1ms, 10s);
    CHECK(clock.startFrame(10s, 10s) == Hundredths{0});
    CHECK(clock.startFrame(10s + 100ms, 10s + 80ms) == Hundredths{10});
    clock.setRedraw(ScreenOf60);
    CHECK(clock.startFrame(10s + 200ms, 10s + 180ms) == Hundredths{18});
    CHECK(clock.startFrame(10s + 300ms, Time::max()) == Hundredths{30});  // new only now, see ScreenFollower
    clock.setRedraw(1ms);
    CHECK(clock.startFrame(10s + 400ms, 10s + 380ms) == Hundredths{40});
}

void skipsLooksItMissed() {
    const FrameClock clock(Hundredths{3}, ScreenOf60, 10s);
    CHECK(clock.nextLook(10s) == 10s + 30ms);
    CHECK(clock.nextLook(10s + 29ms) == 10s + 30ms);
    CHECK(clock.nextLook(10s + 100ms) == 10s + 120ms);
    CHECK(clock.nextLook(9s) == 10s);
}

void lastsAtLeastOneFrame() {
    FrameClock clock(Hundredths{5}, ScreenOf60, 1s);
    CHECK(clock.lengthAt(1s) == ShortestDelay);
    CHECK(clock.startFrame(1s, 1s) == Hundredths{0});
    CHECK(clock.lengthAt(1s + 4ms) == ShortestDelay);
}

}  // namespace

int main() {
    givesTheSameGifOnEveryScreen();
    neverShowsAFrameTooShort();
    keepsMovementEven();
    doesNotCountPauses();
    goesOnWithAnotherScreen();
    skipsLooksItMissed();
    lastsAtLeastOneFrame();
    return snip::test::checkResult();
}
