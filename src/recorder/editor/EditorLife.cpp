#include "recorder/editor/EditorLife.h"

#include "core/FileNames.h"
#include "recorder/KnownFailure.h"

#include <chrono>
#include <utility>

namespace snip::recorder::editor {
namespace {

using What = link::Message::What;
using Task = SaveDesk::Task;
using Failure = SaveDesk::Failure;

// How often to look whether the app is still there, while only its card leads back to us.
constexpr EditorLife::Time BetweenLooks = std::chrono::seconds(2);

}  // namespace

EditorLife::EditorLife(EditorModel& model, SaveDesk::Setup setup, FinishedGif& gif, SaveDesk::App& app, Window& window)
    : model_(model),
      app_(app),
      window_(window),
      desk_(std::move(setup), gif, app, [this](const SaveDesk::Outcome& outcome) { hear(outcome); }) {}

// An older version that is still on its way would replace what is there.
bool EditorLife::isSafe() const { return desk_.isSaving() ? desk_.isSaving(model_.clip()) : !model_.hasUnsavedChanges(); }

bool EditorLife::canSave() const { return !isSafe() || (place().empty() && !desk_.isSaving()); }

void EditorLife::save() {
    if (asksForPlace()) {
        saveAs();
        return;
    }
    desk_.ask(Task::Save, model_.clip());
    window_.tellAboutSaving();
}

void EditorLife::saveAs() { (void)saveSomewhere(true); }

bool EditorLife::saveSomewhere(bool alsoVideo) {
    // Everything goes on while Windows' own window for it is open.
    if (std::exchange(isChoosing_, true)) {
        return false;
    }
    const std::optional<std::wstring> place = window_.choosePlace(this->place(), alsoVideo);
    isChoosing_ = false;
    if (!place || state_ == State::Ended) {
        return false;
    }
    if (isVideo(*place)) {
        ++videos_;
        window_.saveVideo(model_.clip(), *place);
        window_.tellAboutSaving();
        return false;
    }
    desk_.saveAs(model_.clip(), *place);
    window_.tellAboutSaving();
    return true;
}

void EditorLife::copy() {
    desk_.ask(Task::Copy, model_.clip());
    window_.tellAboutSaving();
}

void EditorLife::close() {
    if (state_ != State::Shown) {
        return;
    }
    if (!isSafe()) {
        state_ = State::Asking;
        window_.askToSave();
    } else {
        leave();
    }
}

void EditorLife::answered(Answer answer) {
    if (state_ != State::Asking) {
        return;
    }
    state_ = State::Shown;
    if (answer == Answer::Cancel || (answer == Answer::Save && asksForPlace() && !saveSomewhere(false))) {
        windowsWaits_ = false;
        return;
    }
    if (answer == Answer::Save) {
        save();  // which does nothing more if it is on its way already
    }
    leave();
}

void EditorLife::forgetProblem() {
    problem_.reset();
    window_.tellAboutSaving();
}

void EditorLife::videoEnded(const std::wstring& file, const std::exception_ptr& failure) {
    --videos_;
    if (failure) {
        problem_ = {.task = Task::Save, .why = knownFailure(failure), .video = file};
    } else if (problem_ && !problem_->video.empty()) {
        problem_.reset();
    }
    window_.tellAboutSaving();
    if (failure && state_ == State::Finishing) {
        comeBack();  // nobody else knows of it
    }
    endIfDone();
}

void EditorLife::leave() {
    state_ = State::Finishing;
    if (!isDone()) {
        windowsWaits_ ? window_.freeze() : window_.hide();
    }
    endIfDone();
}

void EditorLife::endIfDone() {
    if (state_ == State::Finishing && isDone()) {
        state_ = State::Ended;
        window_.end();
    }
}

bool EditorLife::comeBack() {
    if (state_ == State::Ended) {
        return false;
    }
    if (state_ != State::Asking) {
        state_ = State::Shown;
        windowsWaits_ = false;
    }
    window_.show();
    return true;
}

void EditorLife::hear(const link::Message& message) {
    if (message.what == What::EndEditor) {
        // In any other state it belongs to a card from before, and there are changes to lose.
        if (state_ == State::Waiting) {
            state_ = State::Finishing;
            endIfDone();
        }
    } else {
        desk_.hear(message);
        endIfDone();
    }
}

bool EditorLife::holdsUpWindows() {
    // Windows may ask again while the window stays only for its sake.
    const bool isInView = state_ == State::Shown || state_ == State::Asking || (state_ == State::Finishing && windowsWaits_);
    windowsWaits_ = isInView && (model_.hasUnsavedChanges() || desk_.isSaving() || isSavingVideo());
    return windowsWaits_;
}

void EditorLife::windowsEnds() {
    if (std::exchange(state_, State::Ended) != State::Ended) {
        desk_.leaveWhatIsFinished();
        window_.end();
    }
}

void EditorLife::hear(const SaveDesk::Outcome& outcome) {
    if (outcome.task == Task::Complain) {
        if (outcome.failure) {
            comeBack();
        }
        return;
    }
    if (outcome.failure) {
        problem_ = {.task = outcome.task, .why = outcome.why};
    } else if (problem_ && problem_->task == outcome.task && problem_->video.empty()) {
        problem_.reset();
    }
    if (outcome.task == Task::Save && !outcome.failure) {
        model_.markSaved(outcome.clip);
        if (state_ == State::Waiting && isSafe()) {
            state_ = State::Finishing;  // the app has saved it after all, so nobody has to come back
        }
    }
    window_.tellAboutSaving();
    if (outcome.task == Task::Copy && !outcome.failure) {
        window_.tellCopied();
    }
    if (state_ != State::Finishing || !outcome.failure) {
        return;
    }
    if (outcome.task == Task::Copy) {
        comeBack();  // the person counts on having it on the clipboard
        return;
    }
    // Only the last save counts, and what the app has is its own to talk about.
    if (*outcome.failure == Failure::Saving || desk_.isSaving()) {
        return;
    }
    if (*outcome.failure == Failure::Writing && outcome.why && !windowsWaits_) {
        state_ = State::Waiting;
        desk_.ask(Task::Complain, outcome.clip, outcome.why);
    } else {
        comeBack();
    }
}

std::optional<EditorLife::Time> EditorLife::goOn(Time now) {
    const std::optional<Time> next = desk_.goOn(now);
    endIfDone();
    if (state_ != State::Waiting || next) {
        return next;
    }
    if (!app_.isThere()) {
        comeBack();
        return std::nullopt;
    }
    return now + BetweenLooks;
}

}  // namespace snip::recorder::editor
