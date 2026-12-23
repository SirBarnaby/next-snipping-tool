#include "Check.h"
#include "GifSamples.h"
#include "recorder/RecordingControl.h"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <system_error>

using namespace std::chrono_literals;
using namespace snip::test;
using snip::recorder::PointerPlace;
using snip::recorder::RecordingControl;
using snip::recorder::RecordingEnd;
using snip::recorder::ShortestDelay;
using Moment = RecordingControl::Moment;
using Time = RecordingControl::Time;

namespace {

constexpr Time Start = 1000s;

// Times below count from the start of the recording.
Moment at(Time time, Time asleep = 0s) { return {.time = Start + time, .asleep = asleep}; }

// A recording of 20 frames a second on a fast screen, so that frames get the time of the look.
struct Recording {
    RecordingControl control{Hundredths{5}, 1ms, Start};

    std::optional<RecordingControl::Shot> picture(Time time, const PointerPlace& pointer = {}) {
        return control.look(at(time), Start + time, pointer);
    }
    std::optional<RecordingControl::Shot> pointer(Time time, const PointerPlace& pointer) {
        return control.look(at(time), std::nullopt, pointer);
    }
    [[nodiscard]] bool endedWith(RecordingEnd reason, int length) const {
        return control.ending() && control.ending()->reason == reason &&
               control.ending()->length == Hundredths{length};
    }
};

void stopsBetweenTwoFrames() {
    Recording recording;
    const auto first = recording.picture(10ms);
    CHECK(first && first->withPicture && first->start == Hundredths{0});
    const auto second = recording.picture(50ms);
    CHECK(second && second->start == Hundredths{5});
    CHECK(!recording.control.ending());
    recording.control.stop(at(70ms));
    CHECK(recording.endedWith(RecordingEnd::Asked, 7));
    CHECK(!recording.picture(100ms));
    recording.control.stop(at(900ms));  // too late to matter
    recording.control.endUnseen(RecordingEnd::Locked, at(901ms));
    CHECK(recording.endedWith(RecordingEnd::Asked, 7));
}

void takesThePointerByItself() {
    const auto arrow = whiteSquare(3);
    const PointerPlace here{.shape = arrow, .left = 5, .top = 5};
    const PointerPlace there{.shape = arrow, .left = 9, .top = 5};
    Recording recording;
    CHECK(!recording.pointer(5ms, here));  // the first frame needs a picture
    CHECK(recording.picture(10ms, here).has_value());
    CHECK(!recording.pointer(50ms, here));  // something changed, but outside the area
    const auto moved = recording.pointer(100ms, there);
    CHECK(moved && !moved->withPicture && moved->pointer == there && moved->start == Hundredths{10});
    const auto gone = recording.pointer(150ms, {});
    CHECK(gone && gone->pointer == PointerPlace{});
    CHECK(!recording.pointer(200ms, {}));
    // What added nothing takes no time away from the next frame.
    const auto next = recording.picture(210ms);
    CHECK(next && next->start == Hundredths{21});
}

void countsNoPause() {
    Recording recording;
    CHECK(recording.picture(0ms).has_value());
    recording.control.pause(at(1s));
    recording.control.pause(at(2s));  // already paused
    CHECK(recording.control.isPaused());
    CHECK(!recording.picture(3s));
    recording.control.resume(at(10s));
    recording.control.resume(at(11s));  // already going
    CHECK(!recording.control.isPaused());
    const auto after = recording.picture(10s + 200ms);
    CHECK(after && after->start == Hundredths{120});
    recording.control.pause(at(11s));
    recording.control.stop(at(60s));
    CHECK(recording.endedWith(RecordingEnd::Asked, 200));
}

void goesOnAfterALoss() {
    Recording recording;
    CHECK(recording.picture(0ms).has_value());
    recording.control.lose(at(1s));  // an admin prompt
    CHECK(!recording.control.ending());
    const auto back = recording.picture(8s);
    CHECK(back && back->start == Hundredths{800});
    recording.control.stop(at(9s));
    CHECK(recording.endedWith(RecordingEnd::Asked, 900));

    Recording stopped;
    CHECK(stopped.picture(0ms).has_value());
    stopped.control.lose(at(1s));
    stopped.control.stop(at(3s));  // behind the prompt the last picture stayed
    CHECK(stopped.endedWith(RecordingEnd::Asked, 300));
}

void endsWhenTheScreenIsTakenAway() {
    for (const RecordingEnd reason : {RecordingEnd::Locked, RecordingEnd::Slept, RecordingEnd::ScreenChanged}) {
        Recording recording;
        CHECK(recording.picture(0ms).has_value());
        recording.control.lose(at(2s));
        recording.control.lose(at(2s + 100ms));
        recording.control.endUnseen(reason, at(2s + 700ms));  // Windows says so a little later
        CHECK(recording.endedWith(reason, 200));

        Recording seen;
        CHECK(seen.picture(0ms).has_value());
        seen.control.lose(at(1s));
        CHECK(seen.picture(2s).has_value());
        seen.control.endUnseen(reason, at(3s));  // that loss was over
        CHECK(seen.endedWith(reason, 300));

        Recording paused;
        CHECK(paused.picture(0ms).has_value());
        paused.control.pause(at(1s));
        paused.control.endUnseen(reason, at(500s));
        CHECK(paused.endedWith(reason, 100));
    }
}

// Whatever comes first after the PC has slept, no time of the sleep is in the GIF.
void neverCountsSleep() {
    constexpr Time Slept = 2h;
    const Moment awake = at(5s + Slept + 300ms, Slept);  // fell asleep after 5 seconds
    const auto check = [&](auto&& first) {
        Recording recording;
        CHECK(recording.picture(0ms).has_value());
        CHECK(recording.picture(4s).has_value());
        first(recording.control);
        CHECK(recording.endedWith(RecordingEnd::Slept, 530));
    };
    check([&](RecordingControl& control) { CHECK(!control.look(awake, awake.time, {})); });
    check([&](RecordingControl& control) { control.stop(awake); });
    check([&](RecordingControl& control) { control.pause(awake); });
    check([&](RecordingControl& control) { control.lose(awake); });
    check([&](RecordingControl& control) { control.endUnseen(RecordingEnd::Slept, awake); });
    check([&](RecordingControl& control) { control.endUnseen(RecordingEnd::Locked, awake); });
    check([&](RecordingControl& control) {
        control.cancel(awake);
        CHECK(!control.isCanceled());  // it was over before
    });

    // The screen went first, then the PC slept.
    Recording lost;
    CHECK(lost.picture(0ms).has_value());
    lost.control.lose(at(3s));
    lost.control.stop(awake);
    CHECK(lost.endedWith(RecordingEnd::Slept, 300));

    // The clocks are never exactly together.
    Recording jitter;
    CHECK(jitter.picture(0ms).has_value());
    CHECK(jitter.control.look(at(1s, 16ms), Start + 1s, {}).has_value());
    jitter.control.stop(at(2s, 16ms));
    CHECK(jitter.endedWith(RecordingEnd::Asked, 200));
}

void neverCountsSleepWhilePaused() {
    constexpr Time Slept = 8h;
    const Moment awake = at(20s + Slept, Slept);
    const auto check = [&](auto&& first) {
        Recording recording;
        CHECK(recording.picture(0ms).has_value());
        recording.control.pause(at(2s));
        first(recording.control);
        CHECK(recording.endedWith(RecordingEnd::Slept, 200));
        CHECK(!recording.picture(21s + Slept));
    };
    check([&](RecordingControl& control) { control.resume(awake); });
    check([&](RecordingControl& control) { control.stop(awake); });
    check([&](RecordingControl& control) { control.endUnseen(RecordingEnd::Slept, at(19s)); });
}

void takesBackACancel() {
    Recording recording;
    CHECK(recording.picture(0ms).has_value());
    recording.control.cancel(at(1s));
    CHECK(recording.control.isCanceled());
    CHECK(!recording.picture(2s));
    recording.control.takeBackCancel();
    CHECK(!recording.control.isCanceled());
    CHECK(recording.endedWith(RecordingEnd::Asked, 100));
}

void saysWhatFailed() {
    const auto endOf = [](const auto& error) {
        Recording recording;
        CHECK(recording.picture(0ms).has_value());
        recording.control.fail(at(1s), std::make_exception_ptr(error));
        CHECK(recording.control.ending() && recording.control.ending()->length == Hundredths{100});
        return recording.control.ending()->reason;
    };
    CHECK(endOf(std::system_error(std::make_error_code(std::errc::no_space_on_device))) == RecordingEnd::DiskFull);
    CHECK(endOf(std::system_error(std::make_error_code(std::errc::io_error))) == RecordingEnd::Failed);
    CHECK(endOf(std::runtime_error("anything")) == RecordingEnd::Failed);
}

void canEndWithoutAFrame() {
    Recording recording;
    recording.control.lose(at(0ms));
    recording.control.stop(at(0ms));
    CHECK(recording.control.ending() && recording.control.ending()->length == ShortestDelay);
}

}  // namespace

int main() {
    stopsBetweenTwoFrames();
    takesThePointerByItself();
    countsNoPause();
    goesOnAfterALoss();
    endsWhenTheScreenIsTakenAway();
    neverCountsSleep();
    neverCountsSleepWhilePaused();
    takesBackACancel();
    saysWhatFailed();
    canEndWithoutAFrame();
    return checkResult();
}
