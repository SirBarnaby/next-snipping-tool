#include "recorder/editor/SaveDesk.h"

#include <algorithm>
#include <chrono>
#include <system_error>
#include <utility>

namespace snip::recorder::editor {
namespace {

using What = link::Message::What;
using namespace std::chrono_literals;

constexpr SaveDesk::Time BetweenLooks = 100ms;  // while the app starts, or works
constexpr SaveDesk::Time AfterRefusal = 1s;
constexpr int MostRefusals = 3;
constexpr SaveDesk::Time ToStart = 10s;
constexpr SaveDesk::Time ToAnswer = 60s;  // a long GIF on a slow network folder

std::optional<SaveFailure> reasonOf(const std::exception_ptr& failure) {
    std::optional<SaveFailure> reason;
    try {
        std::rethrow_exception(failure);
    } catch (const std::system_error& error) {
        if (error.code() == std::errc::no_space_on_device) {
            reason = SaveFailure::DiskFull;
        } else if (error.code() == std::errc::permission_denied) {
            reason = SaveFailure::NoPermission;
        }
    } catch (...) {  // nothing that a person could do something about
        reason.reset();
    }
    return reason;
}

}  // namespace

SaveDesk::SaveDesk(Setup setup, FinishedGif& gif, App& app)
    : setup_(std::move(setup)), gif_(gif), app_(app), appHas_(setup_.recorded) {}

void SaveDesk::ask(Task task, const Clip& clip, Time now, std::optional<SaveFailure> why) {
    // The same once more, before it was done.
    if (!jobs_.empty() && jobs_.back().task == task && jobs_.back().clip == clip) {
        return;
    }
    jobs_.push_back({.task = task, .clip = clip, .why = why});
    if (jobs_.size() == 1) {
        begin(jobs_.front(), now);
    }
}

bool SaveDesk::isSaving() const { return std::ranges::find(jobs_, Task::Save, &Job::task) != jobs_.end(); }

bool SaveDesk::isSaving(const Clip& clip) const {
    const auto last = std::ranges::find(jobs_.rbegin(), jobs_.rend(), Task::Save, &Job::task);
    return last != jobs_.rend() && last->clip == clip;
}

bool SaveDesk::isAllHandedOver() const noexcept {
    return jobs_.empty() ||
           (jobs_.size() == 1 && jobs_.front().task == Task::Save && jobs_.front().state == State::Waiting);
}

void SaveDesk::leaveWhatIsFinished() noexcept {
    if (!jobs_.empty() && jobs_.front().task == Task::Save && jobs_.front().file) {
        std::exchange(jobs_.front().file, nullptr)->giveAway();
    }
}

void SaveDesk::begin(Job& job, Time now) {
    if (job.task == Task::Complain || (job.task == Task::Copy && job.clip == appHas_)) {
        job.state = State::Reaching;
        job.next = now;
        return;
    }
    if (job.clip == appHas_) {
        if (!setup_.saved.place.empty()) {
            end(std::nullopt, std::nullopt, now);
            return;
        }
        gif_.recordedIsReplaced();  // it has no file yet, so the app needs one
    }
    job.state = State::Writing;
    gif_.whenFinished(job.clip, [this, alive = std::weak_ptr(alive_), later = setup_.later](const FinishedGif::Result& result) {
        later([this, alive, result] {
            if (!alive.expired()) {
                take(result, Time{0});
            }
        });
    });
}

void SaveDesk::take(const FinishedGif::Result& result, Time now) {
    if (jobs_.empty() || jobs_.front().state != State::Writing || jobs_.front().clip != result.clip) {
        return;
    }
    if (result.failure) {
        end(Failure::Writing, reasonOf(result.failure), now);
        return;
    }
    Job& job = jobs_.front();
    job.file = result.file;
    job.path = job.file->close();
    job.state = State::Reaching;
    job.next = now;
}

std::optional<SaveDesk::Time> SaveDesk::goOn(Time now) {
    if (jobs_.empty()) {
        return std::nullopt;
    }
    Job& job = jobs_.front();
    if (job.state == State::Reaching && now >= job.next) {
        reach(job, now);
    } else if (job.state == State::Waiting && (now >= job.gaveUpAt || !app_.isThere())) {
        end(Failure::Reaching, std::nullopt, now);
    }
    if (jobs_.empty() || jobs_.front().state == State::Writing) {
        return std::nullopt;  // take() goes on
    }
    return jobs_.front().state == State::Reaching ? std::max(jobs_.front().next, now) : now + BetweenLooks;
}

void SaveDesk::reach(Job& job, Time now) {
    if (!app_.isThere()) {
        if (!job.started) {
            job.started = now;
            app_.start();
        } else if (now - *job.started >= ToStart) {
            end(Failure::Reaching, std::nullopt, now);
            return;
        }
        job.next = now + BetweenLooks;
        return;
    }
    const link::Message message{.what = job.task == Task::Save   ? What::SaveGif
                                        : job.task == Task::Copy ? What::CopyGif
                                                                 : What::GifNotSaved,
                                .recording = setup_.recording,
                                .why = job.why.value_or(SaveFailure{}),
                                .file = job.path,
                                .saved = setup_.saved};
    if (app_.send(message)) {
        if (job.task == Task::Complain) {  // there is no answer to that
            end(std::nullopt, std::nullopt, now);
            return;
        }
        if (job.file) {
            std::exchange(job.file, nullptr)->giveAway();
        }
        job.state = State::Waiting;
        job.gaveUpAt = now + ToAnswer;
    } else if (++job.refusals == MostRefusals) {
        end(Failure::Reaching, std::nullopt, now);
    } else {
        job.next = now + AfterRefusal;
    }
}

void SaveDesk::hear(const link::Message& message, Time now) {
    if (message.recording != setup_.recording) {
        return;
    }
    const bool waits = !jobs_.empty() && jobs_.front().state == State::Waiting;
    const bool saved = message.what == What::GifSaved;
    if (saved && refused_ && !(waits && jobs_.front().task == Task::Save)) {
        // The app has tried again, and this time it worked.
        setup_.saved = message.saved;
        appHas_ = std::exchange(refused_, std::nullopt);
        gif_.recordedIsReplaced();
        setup_.tell({.task = Task::Save, .clip = *appHas_, .failure = std::nullopt, .why = std::nullopt});
        return;
    }
    if (!waits) {
        return;
    }
    Job& job = jobs_.front();
    if (message.what == What::GifNotSaved && job.path.empty()) {
        // It was to copy a GIF that it had, but somebody has moved or changed that file.
        appHas_.reset();
        gif_.recordedIsReplaced();
        begin(job, now);
    } else if (message.what == What::GifNotSaved) {
        if (job.task == Task::Save) {
            refused_ = job.clip;
        }
        end(Failure::Saving, message.why, now);
    } else if (saved && job.task == Task::Save) {
        setup_.saved = message.saved;
        appHas_ = job.clip;
        refused_.reset();
        gif_.recordedIsReplaced();
        end(std::nullopt, std::nullopt, now);
    } else if (message.what == What::GifCopied && job.task == Task::Copy) {
        end(std::nullopt, std::nullopt, now);
    }
}

void SaveDesk::end(std::optional<Failure> failure, std::optional<SaveFailure> why, Time now) {
    const Job job = std::move(jobs_.front());
    jobs_.pop_front();
    // Before anybody hears of it, because they may ask for more.
    if (!jobs_.empty()) {
        begin(jobs_.front(), now);
    }
    setup_.tell({.task = job.task, .clip = job.clip, .failure = failure, .why = why});
}

}  // namespace snip::recorder::editor
