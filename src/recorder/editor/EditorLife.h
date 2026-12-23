#pragma once

#include "recorder/editor/EditorModel.h"
#include "recorder/editor/SaveDesk.h"

#include <optional>

namespace snip::recorder::editor {

// When the editor's window asks, hides, comes back and ends, and what has become of saving. The
// window hides at once when it is closed, but the editor goes on until the app has the new GIF.
// So no edit is lost until the person drops it.
class EditorLife {
public:
    using Time = SaveDesk::Time;
    enum class Answer { Save, DontSave, Cancel };

    class Window {
    public:
        Window() = default;
        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;
        virtual ~Window() = default;

        virtual void askToSave() = 0;  // the answer goes to answered()
        virtual void hide() = 0;
        virtual void show() = 0;  // and to the front, also when it shows already
        virtual void end() = 0;
        virtual void tellAboutSaving() = 0;  // problem() or isSaving() may say something else
    };

    // What went wrong last. The app says nothing about it as long as the window shows.
    struct Problem {
        SaveDesk::Task task;
        std::optional<SaveFailure> why;
    };

    // Uses all of these until it is destroyed. `setup` needs no `tell`.
    EditorLife(EditorModel& model, SaveDesk::Setup setup, FinishedGif& gif, SaveDesk::App& app, Window& window);

    // ---- The person ----

    void save(Time now);
    void copy(Time now);
    void close();
    void answered(Answer answer, Time now);
    void forgetProblem();

    // ---- The app ----

    void hear(const link::Message& message, Time now);
    // Windows shuts down, and nothing may hold it up.
    void windowsEnds();

    // Goes on with what is waiting. Call it again at the time it returns, if any.
    std::optional<Time> goOn(Time now);

    [[nodiscard]] const std::optional<Problem>& problem() const noexcept { return problem_; }
    [[nodiscard]] bool isSaving() const { return desk_.isSaving(); }
    [[nodiscard]] bool isAsking() const noexcept { return state_ == State::Asking; }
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
    void leave();
    void comeBack();
    void endIfDone();

    EditorModel& model_;
    SaveDesk::App& app_;
    Window& window_;
    SaveDesk desk_;
    State state_ = State::Shown;
    std::optional<Problem> problem_;
};

}  // namespace snip::recorder::editor
