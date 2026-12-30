#include "recorder/editor/SaveDesk.h"

#include "recorder/KnownFailure.h"

#include <algorithm>
#include <chrono>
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
constexpr SaveDesk::Time ToRefuse = 3s;   // it only moves a file on the same disk

What messageFor(SaveDesk::Task task) noexcept {
    switch (task) {
        case SaveDesk::Task::Save: return What::SaveGif;
        case SaveDesk::Task::Copy: return What::CopyGif;
        default: return What::GifNotSaved;
    }
}

}  // namespace

SaveDesk::SaveDesk(Setup setup, FinishedGif& gif, App& app, std::function<void(const Outcome&)> tell)
    : setup_(std::move(setup)), gif_(gif), app_(app), tell_(std::move(tell)), appHas_(setup_.recorded) {}

void SaveDesk::ask(Task task, const Clip& clip, std::optional<SaveFailure> why) {
    add({.task = task, .clip = clip, .why = why, .target = task == Task::Save ? target_ : std::wstring{}});
}

void SaveDesk::saveAs(const Clip& clip, const std::wstring& target) {
    target_ = target;
    ask(Task::Save, clip);
}

void SaveDesk::add(Job job) {
    // The same once more, before it was done.
    if (!jobs_.empty() && jobs_.back().task == job.task && jobs_.back().clip == job.clip && jobs_.back().target == job.target) {
        return;
    }
    jobs_.push_back(std::move(job));
    if (jobs_.size() == 1) {
        begin(jobs_.front());
    }
}

bool SaveDesk::isSaving() const { return std::ranges::find(jobs_, Task::Save, &Job::task) != jobs_.end(); }

bool SaveDesk::isSaving(const Clip& clip) const {
    const auto last = std::ranges::find(jobs_.rbegin(), jobs_.rend(), Task::Save, &Job::task);
    return last != jobs_.rend() && last->clip == clip;
}

bool SaveDesk::isAllHandedOver() const noexcept {
    return jobs_.empty() ||
           (jobs_.size() == 1 && jobs_.front().task == Task::Save && jobs_.front().isKept);
}

void SaveDesk::leaveWhatIsFinished() noexcept {
    if (!jobs_.empty() && jobs_.front().task == Task::Save && jobs_.front().file) {
        jobs_.front().file->giveAway();
    }
}

void SaveDesk::begin(Job& job) {
    if (job.task == Task::Complain || (job.task == Task::Copy && job.clip == appHas_)) {
        job.state = State::Reaching;
        return;
    }
    if (job.clip == appHas_) {
        if (job.target.empty() && !setup_.saved.place.empty()) {
            end();
            return;
        }
        gif_.recordedIsReplaced();  // the file that the app has isn't for this, so it needs another one
    }
    job.state = State::Writing;
    gif_.whenFinished(job.clip, [this, alive = std::weak_ptr(alive_), later = setup_.later](const FinishedGif::Result& result) {
        later([this, alive, result] {
            if (!alive.expired()) {
                take(result);
            }
        });
    });
}

void SaveDesk::take(const FinishedGif::Result& result) {
    if (jobs_.empty() || jobs_.front().state != State::Writing || jobs_.front().clip != result.clip) {
        return;
    }
    if (result.failure) {
        end(Failure::Writing, knownFailure(result.failure));
        return;
    }
    Job& job = jobs_.front();
    job.file = result.file;
    job.path = job.file->close();
    job.bytes = result.bytes;
    job.frameBytes = result.written.frameBytes;
    job.state = State::Reaching;
}

std::optional<SaveDesk::Time> SaveDesk::goOn(Time now) {
    if (jobs_.empty()) {
        return std::nullopt;
    }
    Job& job = jobs_.front();
    if (job.state == State::Reaching && now >= job.next) {
        reach(job, now);
    } else if (job.state == State::Waiting && !job.isKept) {
        job.isKept = now >= job.takenAt + ToRefuse || !app_.isThere();  // and then an editor without a window ends
    } else if (job.state == State::Waiting && (now >= job.takenAt + ToAnswer || !app_.isThere())) {
        // It may still answer, late, and then it is saved after all.
        if (job.task == Task::Save && app_.isThere()) {
            refused_ = job.clip;
        }
        end(Failure::Reaching);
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
            end(Failure::Reaching);
            return;
        }
        job.next = now + BetweenLooks;
        return;
    }
    // Together with the GIF, so the app never has one without the other. A copy is for the clipboard
    // only, and what was saved stays as it is.
    const Offer offer = job.task == Task::Save && setup_.offer ? setup_.offer(job.clip, job.bytes, job.frameBytes) : Offer{};
    const link::Message message{.what = messageFor(job.task),
                                .recording = setup_.recording,
                                .why = job.why.value_or(SaveFailure{}),
                                .hides = job.task == Task::Save && job.clip.hides,
                                // Unchanged it is a copy of the whole file.
                                .isPart = job.task == Task::Save && setup_.isPart && job.clip != setup_.recorded,
                                .target = job.target,
                                .file = job.path,
                                .saved = setup_.saved,
                                .edited = offer.edited};
    if (app_.send(message)) {
        if (job.task == Task::Complain) {  // there is no answer to that
            end();
            return;
        }
        if (job.file) {
            job.file->giveAway();
        }
        if (job.task == Task::Save) {
            // The old GIF may be gone from now on, whatever the answer is.
            appHas_.reset();
            gif_.recordedIsReplaced();
        }
        job.state = State::Waiting;
        job.takenAt = now;
    } else if (++job.refusals == MostRefusals) {
        end(Failure::Reaching);
    } else {
        job.next = now + AfterRefusal;
    }
}

void SaveDesk::hear(const link::Message& message) {
    if (message.recording != setup_.recording) {
        return;
    }
    const bool waits = !jobs_.empty() && jobs_.front().state == State::Waiting;
    const bool saved = message.what == What::GifSaved;
    if (saved && refused_ && !(waits && jobs_.front().task == Task::Save)) {
        // The app has tried again, and this time it worked.
        const Clip clip = *refused_;
        appHasNow(clip, message.saved);
        tell_({.task = Task::Save, .clip = clip, .failure = std::nullopt, .why = std::nullopt});
        return;
    }
    if (!waits) {
        return;
    }
    Job& job = jobs_.front();
    if (message.what == What::GifNotSaved) {
        if (message.isCopy == (job.task == Task::Copy)) {  // or it is about one from before
            hearNo(job, message);
        }
    } else if (saved && job.task == Task::Save) {
        appHasNow(job.clip, message.saved);
        end();
    } else if (message.what == What::GifCopied && job.task == Task::Copy) {
        end();
    }
}

void SaveDesk::hearNo(Job& job, const link::Message& message) {
    if (message.isLost && job.path.empty()) {
        // It was to copy a GIF that it had, but somebody has moved or changed that file.
        appHas_.reset();
        gif_.recordedIsReplaced();
        begin(job);
    } else if (message.isLost) {
        // The changes are only here, and so is the file, which nobody needs like this.
        job.file->takeBack();
        end(Failure::Writing, message.why);
    } else if (job.task == Task::Copy) {
        end(Failure::Saving);  // another program had the clipboard
    } else {
        refused_ = job.clip;
        end(Failure::Saving, message.why);
    }
}

void SaveDesk::appHasNow(const Clip& clip, const link::Message::Saved& where) {
    setup_.saved = where;
    setup_.isPart = setup_.isPart && clip == setup_.recorded;  // or the app has a new one, which is whole
    appHas_ = clip;
    refused_.reset();
    gif_.recordedIsReplaced();
}

void SaveDesk::end(std::optional<Failure> failure, std::optional<SaveFailure> why) {
    const Job job = std::move(jobs_.front());
    jobs_.pop_front();
    // It is there, or the person has to choose another one. If only the app was gone, it is still right.
    if (job.task == Task::Save && job.target == target_ && failure != Failure::Reaching) {
        target_.clear();
    }
    // Before anybody hears of it, because they may ask for more.
    if (!jobs_.empty()) {
        begin(jobs_.front());
    }
    tell_({.task = job.task, .clip = job.clip, .failure = failure, .why = why});
}

}  // namespace snip::recorder::editor
