#include "recorder/RecordingControl.h"

#include <algorithm>
#include <system_error>

namespace snip::recorder {
namespace {

// The two clocks that tell how long the PC slept are up to 16 ms apart.
constexpr RecordingControl::Time LeastSleep = std::chrono::milliseconds{100};

RecordingEnd reasonOf(const std::exception_ptr& failure) {
    RecordingEnd reason = RecordingEnd::Failed;
    try {
        std::rethrow_exception(failure);
    } catch (const std::system_error& error) {
        if (error.code() == std::errc::no_space_on_device) {
            reason = RecordingEnd::DiskFull;
        }
    } catch (...) {  // any other failure is one that nobody can do anything about
        reason = RecordingEnd::Failed;
    }
    return reason;
}

}  // namespace

RecordingControl::RecordingControl(Hundredths step, Time redraw, Time now) : clock_(step, redraw, now) {}

std::optional<RecordingControl::Shot> RecordingControl::look(const Moment& now, std::optional<Time> appeared,
                                                             const PointerPlace& pointer) {
    if (!goesOn(now) || paused_) {
        return std::nullopt;
    }
    lostSince_.reset();
    if (!appeared && (!hasPicture_ || pointer == pointer_)) {
        return std::nullopt;
    }
    hasPicture_ = true;
    pointer_ = pointer;
    return Shot{.withPicture = appeared.has_value(),
                .pointer = pointer,
                .start = clock_.startFrame(now.time, appeared)};
}

void RecordingControl::lose(const Moment& now) {
    if (goesOn(now) && !paused_ && !lostSince_) {
        lostSince_ = now.time;
    }
}

void RecordingControl::pause(const Moment& pressed) {
    if (goesOn(pressed) && !paused_) {
        clock_.pause(pressed.time);
        lostSince_.reset();
        paused_ = true;
    }
}

void RecordingControl::resume(const Moment& now) {
    if (goesOn(now) && paused_) {
        clock_.resume(now.time);
        paused_ = false;
    }
}

void RecordingControl::stop(const Moment& pressed, RecordingEnd reason) {
    if (goesOn(pressed)) {
        end(reason, pressed.time);
    }
}

void RecordingControl::cancel(const Moment& pressed) {
    if (goesOn(pressed)) {
        end(RecordingEnd::Asked, pressed.time);
        canceled_ = true;
    }
}

void RecordingControl::endUnseen(RecordingEnd reason, const Moment& now) {
    if (goesOn(now)) {
        endWhenLastSeen(reason, now.time);
    }
}

void RecordingControl::fail(const Moment& now, const std::exception_ptr& failure) {
    if (goesOn(now)) {
        end(reasonOf(failure), now.time);
    }
}

// Also ends it if the PC has slept, at the moment it fell asleep.
bool RecordingControl::goesOn(const Moment& now) {
    if (!ending_ && now.asleep >= LeastSleep) {
        endWhenLastSeen(RecordingEnd::Slept, now.time - now.asleep);
    }
    return !ending_;
}

// Windows takes the screen away a little before it says why. What was seen last must not stay
// for that time too.
void RecordingControl::endWhenLastSeen(RecordingEnd reason, Time at) {
    end(reason, std::min(at, lostSince_.value_or(at)));
}

void RecordingControl::end(RecordingEnd reason, Time at) {
    ending_ = {.reason = reason, .length = clock_.lengthAt(at)};
}

}  // namespace snip::recorder
