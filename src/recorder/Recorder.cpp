#include "recorder/Recorder.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace snip::recorder {
namespace {

constexpr Hundredths Second{100};

}  // namespace

Recorder::Recorder(Setup setup, gif::GifSink& sink, gif::EncodingThreads& threads, Events events)
    : now_(std::move(setup.now)),
      events_(std::move(events)),
      control_(setup.step, setup.redraw, now_().time),
      missed_(TileSet::all(setup.store->grid())),
      pipeline_(std::move(setup.store), setup.showsPointer, sink, threads,
                {.kept = events_.kept,
                 .written =
                     [this](const std::exception_ptr& failure) {
                         {
                             const std::scoped_lock lock(mutex_);
                             isWhole_ = failure == nullptr;
                         }
                         changed_.notify_all();
                         events_.written(failure);
                     },
                 .failed = [this](const std::exception_ptr& failure) { fail(failure); },
                 .stored = std::move(setup.stored)},
                setup.prepareWriting, setup.prepareKeeping) {
    reader_ = std::jthread([this, prepare = std::move(setup.prepareKeeping)](const std::stop_token& stop) {
        if (prepare) {
            prepare();
        }
        readPictures(stop);
    });
}

Recorder::~Recorder() {
    std::unique_lock lock(mutex_);
    goes_ = true;
    changed_.notify_all();
    changed_.wait(lock, [this] { return rescuers_ == 0; });
}

// Lets the control decide, and does what follows if that was the end. Whoever hears that it
// ended by itself hears it before the pipeline reports anything.
template <typename Decision>
void Recorder::decide(const Decision& decision) {
    std::optional<RecordingEnd> reason;
    bool canceled = false;
    {
        const std::scoped_lock lock(mutex_);
        const bool wasOver = control_.ending().has_value();
        decision(control_);
        if (!wasOver && control_.ending()) {
            reason = control_.ending()->reason;
            canceled = control_.isCanceled();
        }
    }
    if (reason && *reason != RecordingEnd::Asked) {
        events_.ended(*reason);
    }
    if (reason && !canceled) {
        finish();
    }
}

void Recorder::finish() {
    {
        const std::scoped_lock lock(mutex_);
        finishes_ = true;
    }
    changed_.notify_all();
}

void Recorder::look(std::optional<Time> appeared, const PointerPlace& pointer, News news) {
    decide([&](RecordingControl& control) {
        std::optional<RecordingControl::Shot> shot = control.look(now_(), appeared, pointer);
        if (!shot) {
            missed_.add(news.tiles);
            return;
        }
        if (waiting_) {
            ++effort_.leftOut;
        }
        if (!shot->withPicture) {
            news = waiting_ ? std::move(waiting_->news) : News{};  // the newest picture must not be lost
        } else {
            // This picture has everything of those before it that nobody has read.
            if (waiting_) {
                news.tiles.add(waiting_->news.tiles);
            }
            news.tiles.add(std::exchange(missed_, {}));
        }
        waiting_ = {.shot = *std::move(shot), .news = std::move(news)};
        changed_.notify_all();
    });
}

Recorder::Time Recorder::nextLook(Time now) {
    const std::scoped_lock lock(mutex_);
    return control_.nextLook(now);
}

void Recorder::lose() {
    decide([&](RecordingControl& control) { control.lose(now_()); });
}

void Recorder::setRedraw(Time redraw) {
    const std::scoped_lock lock(mutex_);
    control_.setRedraw(redraw);
}

void Recorder::pause(Time pressed) {
    decide([&](RecordingControl& control) { control.pause({.time = pressed, .asleep = now_().asleep}); });
}

void Recorder::resume() {
    decide([&](RecordingControl& control) { control.resume(now_()); });
}

void Recorder::stop(Time pressed) {
    decide([&](RecordingControl& control) { control.stop({.time = pressed, .asleep = now_().asleep}); });
}

void Recorder::cancel(Time pressed) {
    decide([&](RecordingControl& control) { control.cancel({.time = pressed, .asleep = now_().asleep}); });
}

void Recorder::takeBackCancel() {
    {
        const std::scoped_lock lock(mutex_);
        if (!control_.isCanceled()) {
            return;
        }
        control_.takeBackCancel();
    }
    finish();
}

void Recorder::endUnseen(RecordingEnd reason) {
    decide([&](RecordingControl& control) { control.endUnseen(reason, now_()); });
}

void Recorder::fail(const std::exception_ptr& failure) {
    decide([&](RecordingControl& control) { control.fail(now_(), failure); });
}

Recorder::Rescue Recorder::rescue(std::chrono::milliseconds longest) {
    const auto until = std::chrono::steady_clock::now() + longest;
    {
        const std::scoped_lock lock(mutex_);
        ++rescuers_;
    }
    decide([&](RecordingControl& control) { control.stop(now_(), RecordingEnd::Restarted); });

    std::unique_lock lock(mutex_);
    Rescue result = Rescue::Nothing;
    if (!control_.isCanceled()) {
        changed_.wait_until(lock, until, [this] { return isWhole_ || goes_; });
        result = isWhole_.value_or(false) ? Rescue::Complete : Rescue::Unfinished;
        if (isWhole_ && pipeline_.isEmpty()) {
            result = Rescue::Nothing;
        }
    }
    --rescuers_;
    changed_.notify_all();
    return result;
}

std::optional<RecordingEnd> Recorder::ending() {
    const std::scoped_lock lock(mutex_);
    return control_.ending() ? std::optional(control_.ending()->reason) : std::nullopt;
}

bool Recorder::isCanceled() {
    const std::scoped_lock lock(mutex_);
    return control_.isCanceled();
}

Recorder::Effort Recorder::effort() {
    const std::scoped_lock lock(mutex_);
    return effort_;
}

void Recorder::readPictures(const std::stop_token& stop) {
    std::unique_lock lock(mutex_);
    while (changed_.wait(lock, stop, [this] { return waiting_ || finishes_; }) && !stop.stop_requested()) {
        if (!waiting_) {
            const Hundredths length = control_.ending()->length;
            lock.unlock();
            pipeline_.stop(length);
            return;
        }
        Waiting next = *std::exchange(waiting_, std::nullopt);
        lock.unlock();
        try {
            hand(std::move(next));
        } catch (...) {  // whatever it is, the frames before it are good
            fail(std::current_exception());
        }
        lock.lock();
    }
}

void Recorder::hand(Waiting next) {
    CapturedFrame frame{.changed = {}, .pointer = std::move(next.shot.pointer), .start = next.shot.start};
    const bool hasNews = next.news.read != nullptr;
    if (hasNews) {
        frame.changed = readNow(std::move(next.news));
    }
    hasPicture_ = hasPicture_ || frame.changed;
    if ((hasNews && !frame.changed) || !hasPicture_) {
        const std::scoped_lock lock(mutex_);
        ++effort_.leftOut;
        return;
    }
    const bool takesThePlaceOfAnother = !pipeline_.hasRoom();
    const Hundredths start = frame.start;
    pipeline_.add(std::move(frame));
    const std::scoped_lock lock(mutex_);
    ++effort_.frames;
    if (takesThePlaceOfAnother) {
        ++effort_.leftOut;
        if (!latest_.empty()) {
            latest_.pop_back();
        }
    } else {
        ++kept_;
    }
    latest_.push_back(start);
    forgetEarly(start);
}

// Those from more than a second ago.
void Recorder::forgetEarly(Hundredths now) {
    while (!latest_.empty() && latest_.front() + Second <= now) {
        latest_.pop_front();
    }
}

Recorder::Progress Recorder::progress() {
    const std::scoped_lock lock(mutex_);
    const Hundredths length = control_.length(now_().time);
    forgetEarly(length);
    // The first second isn't over yet.
    const auto over = std::clamp(length, Second / 5, Second);
    const auto perSecond = (static_cast<std::int64_t>(latest_.size()) * Second.count() + over.count() / 2) / over.count();
    return {.length = length, .frames = kept_, .framesPerSecond = static_cast<int>(perSecond)};
}

std::optional<Patch> Recorder::readNow(News news) {
    const Time start = now_().time;
    Patch patch = pipeline_.sparePatch();
    patch.begin(std::move(news.tiles));
    try {
        news.read(patch);
    } catch (const NotShown&) {
        // The next picture brings what is missing, also if it waits already.
        const std::scoped_lock lock(mutex_);
        (waiting_ && waiting_->news.read ? waiting_->news.tiles : missed_).add(patch.tiles());
        return std::nullopt;
    }
    const Time took = now_().time - start;
    const std::scoped_lock lock(mutex_);
    ++effort_.read;
    effort_.reading += took;
    effort_.longestRead = std::max(effort_.longestRead, took);
    return patch;
}

}  // namespace snip::recorder
