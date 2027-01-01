#pragma once

#include "recorder/editor/EditorModel.h"
#include "recorder/editor/SaveDesk.h"

#include <exception>
#include <optional>

namespace snip::recorder::editor {

// When the editor's window asks, hides, comes back and ends, and what has become of saving. The
// window hides at once when it is closed, but the editor goes on until the app has the new GIF.
// So no edit is lost until the person drops it.
class EditorLife {
public:
    using Time = SaveDesk::Time;
    using Answer = SaveAnswer;

    class Window {
    public:
        Window() = default;
        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;
        virtual ~Window() = default;

        virtual void askToSave() = 0;  // the answer goes to answered()
        // Lets the person choose the file, and waits for that. `place` is the one that the GIF has, if any. With
        // `alsoVideo` it can be one for a video.
        [[nodiscard]] virtual std::optional<std::wstring> choosePlace(const std::wstring& place, bool alsoVideo) = 0;
        // In the background. How it went goes to videoEnded().
        virtual void saveVideo(const Clip& clip, const std::wstring& file) = 0;
        virtual void hide() = 0;
        virtual void freeze() = 0;  // stays in view, but nothing can be done in it any more
        virtual void show() = 0;    // and to the front, also when it shows already
        virtual void end() = 0;
        virtual void tellAboutSaving() = 0;  // problem() or isBusy() may say something else
        virtual void tellCopied() = 0;
    };

    // What went wrong last. The app says nothing about it as long as the window shows.
    struct Problem {
        SaveDesk::Task task;
        std::optional<SaveFailure> why;
        std::wstring video = {};  // the file, if it is about one
    };

    // Uses all of these until it is destroyed.
    EditorLife(EditorModel& model, SaveDesk::Setup setup, FinishedGif& gif, SaveDesk::App& app, Window& window);

    // ---- The person ----

    void save();    // asks for a place if it has none
    void saveAs();  // always asks
    void copy();
    void close();
    void answered(Answer answer);
    void forgetProblem();
    void videoEnded(const std::wstring& file, const std::exception_ptr& failure);

    // ---- The app ----

    // Edit was pressed again: shows the window, wherever it was. False if there is none any more, and
    // then it takes a new editor.
    bool comeBack();
    // Everything else.
    void hear(const link::Message& message);
    // Windows wants to shut down. True if changes would be lost that the person can see, or are
    // still being saved. Windows waits then, but only for a window in view, so it stays there
    // until the app has everything. An editor without a window holds nothing up.
    [[nodiscard]] bool holdsUpWindows();
    // Windows shuts down, whatever is lost.
    void windowsEnds();

    // Goes on with what is waiting. Call it again at the time it returns, if any.
    std::optional<Time> goOn(Time now);

    [[nodiscard]] const std::optional<Problem>& problem() const noexcept { return problem_; }
    // Whether a GIF is on its way to the file or the clipboard.
    [[nodiscard]] bool isBusy() const noexcept { return desk_.isBusy(); }
    [[nodiscard]] bool isSavingVideo() const noexcept { return videos_ > 0; }
    // Whether there is anything to save that isn't saved already, or on its way.
    [[nodiscard]] bool canSave() const;
    [[nodiscard]] bool isAsking() const noexcept { return state_ == State::Asking; }
    // Whether save() has to ask where.
    [[nodiscard]] bool asksForPlace() const { return !desk_.hasPlace(); }
    // Where the app has the GIF.
    [[nodiscard]] const std::wstring& place() const noexcept { return desk_.saved().place; }

private:
    enum class State {
        Shown,
        Asking,
        Finishing,  // hidden, until the app has everything
        Waiting,    // hidden, because the GIF couldn't be written. The app's card says so
        Ended,
    };

    void hear(const SaveDesk::Outcome& outcome);
    // Whether the GIF will be what the window shows, if nothing more is done.
    [[nodiscard]] bool isSafe() const;
    // False if the person thought better of it, or wanted a video, which leaves the GIF as it was.
    [[nodiscard]] bool saveSomewhere(bool alsoVideo);
    void leave();
    [[nodiscard]] bool isDone() const noexcept { return desk_.isAllHandedOver() && !isSavingVideo(); }
    void endIfDone();

    EditorModel& model_;
    SaveDesk::App& app_;
    Window& window_;
    SaveDesk desk_;
    State state_ = State::Shown;
    bool windowsWaits_ = false;
    bool isChoosing_ = false;
    int videos_ = 0;  // on their way
    std::optional<Problem> problem_;
};

}  // namespace snip::recorder::editor
