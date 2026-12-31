#pragma once

#include "recorder/FrameClock.h"
#include "recorder/Hundredths.h"
#include "recorder/Pointer.h"

#include <exception>
#include <optional>

namespace snip::recorder {

// Why a recording is over.
enum class RecordingEnd {
    Asked,  // Stop or Cancel
    Locked,
    Slept,
    ScreenChanged,
    DiskFull,
    Restarted,  // the app got stuck and starts itself again
    Failed,
};

// Decides what belongs into a recording and when it is over. It only works with the times it is
// given, so a recording of an hour can be tested at once. For one thread at a time.
class RecordingControl {
public:
    using Time = FrameClock::Time;

    // A time, and how long the PC has slept since the recording began. The clock goes on while
    // the PC sleeps, and Windows doesn't always say in time that it is about to.
    struct Moment {
        Time time{0};
        Time asleep{0};
    };

    // What to record of a look at the screen.
    struct Shot {
        bool withPicture = false;  // if not, only the pointer is different
        PointerPlace pointer;
        Hundredths start{0};
    };

    struct Ending {
        RecordingEnd reason = RecordingEnd::Asked;
        Hundredths length{0};
    };

    RecordingControl(Hundredths step, Time redraw, Time now);

    // `appeared` is when the screen began to show a change in the recorded area, or nothing if
    // there was none. Returns nothing if this look adds nothing.
    [[nodiscard]] std::optional<Shot> look(const Moment& now, std::optional<Time> appeared,
                                           const PointerPlace& pointer);
    [[nodiscard]] Time nextLook(Time now) const { return clock_.nextLook(now); }
    void setRedraw(Time redraw) noexcept { clock_.setRedraw(redraw); }  // of another screen

    // The screen can't be seen, for example behind an admin prompt. That isn't the end: the last
    // picture stays until the next look.
    void lose(const Moment& now);

    void pause(const Moment& pressed);
    void resume(const Moment& now);

    // The end of a recording. Only the first one counts.
    void stop(const Moment& pressed, RecordingEnd reason = RecordingEnd::Asked);
    // The PC was locked, is about to sleep, or changed its screen.
    void endUnseen(RecordingEnd reason, const Moment& now);
    void fail(const Moment& now, const std::exception_ptr& failure);

    // Ends it like stop(), but it isn't finished until that is taken back.
    void cancel(const Moment& pressed);
    void takeBackCancel() noexcept { canceled_ = false; }

    [[nodiscard]] bool isPaused() const noexcept { return paused_; }
    [[nodiscard]] bool isCanceled() const noexcept { return canceled_; }
    // How long the GIF is if it ends now, or how long it is.
    [[nodiscard]] Hundredths length(Time now) const { return ending_ ? ending_->length : clock_.lengthAt(now); }
    // Nothing while it goes on.
    [[nodiscard]] const std::optional<Ending>& ending() const noexcept { return ending_; }

private:
    [[nodiscard]] bool goesOn(const Moment& now);
    void endWhenLastSeen(RecordingEnd reason, Time at);
    void end(RecordingEnd reason, Time at);

    FrameClock clock_;
    bool paused_ = false;
    bool canceled_ = false;
    bool hasPicture_ = false;
    PointerPlace pointer_;           // in the latest shot
    std::optional<Time> lostSince_;  // when the screen could no longer be seen
    std::optional<Ending> ending_;
};

}  // namespace snip::recorder
