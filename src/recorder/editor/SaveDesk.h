#pragma once

#include "core/Saving.h"
#include "link/Message.h"
#include "recorder/Clip.h"
#include "recorder/FrameClock.h"
#include "recorder/editor/FinishedGif.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>

namespace snip::recorder::editor {

// Brings finished GIFs to the app, which alone decides where they go. One after the other, while
// editing goes on. For one thread, and it never waits.
class SaveDesk {
public:
    using Time = FrameClock::Time;
    enum class Task { Save, Copy };

    // The app, as seen from here.
    class App {
    public:
        App() = default;
        App(const App&) = delete;
        App& operator=(const App&) = delete;
        virtual ~App() = default;

        [[nodiscard]] virtual bool isThere() = 0;
        // Whether it has taken the message.
        [[nodiscard]] virtual bool send(const link::Message& message) = 0;
        // Starts it again. It is there a little later, or not.
        virtual void start() = 0;
    };

    struct Outcome {
        Task task = Task::Save;
        Clip clip;
        bool isDone = false;
        std::optional<SaveFailure> why;  // empty if nobody knows, or the app can't be reached
    };

    struct Setup {
        std::uint64_t recording = 0;  // its number in the app
        Clip recorded;                // what the app has the GIF of
        link::Message::Saved saved;
        // Has something done on the thread of the desk, a little later. Comes from any thread.
        std::function<void(std::function<void()>)> later;
        // How it went. A save that failed can still succeed afterwards, when the app has tried
        // again. Then it tells again.
        std::function<void(const Outcome&)> tell;
    };

    // Uses all of these until it is destroyed.
    SaveDesk(Setup setup, FinishedGif& gif, App& app);
    SaveDesk(const SaveDesk&) = delete;
    SaveDesk& operator=(const SaveDesk&) = delete;

    void ask(Task task, const Clip& clip, Time now);
    // An answer of the app.
    void hear(const link::Message& message, Time now);
    // Goes on with what is waiting. Call it again at the time it returns, if any.
    std::optional<Time> goOn(Time now);

    [[nodiscard]] bool isBusy() const noexcept { return !jobs_.empty(); }

    // Once the window is closed nobody can save again. From then on a finished GIF that the app
    // doesn't take stays in its folder, and its next start finds it.
    void keepWhatIsLeft() noexcept { keepsLeft_ = true; }

private:
    enum class State { New, Writing, Reaching, Waiting };
    struct Job {
        Task task;
        Clip clip;
        State state = State::New;
        std::shared_ptr<NewGif> file;  // until the app has it. Null if it has the GIF already
        std::wstring path;
        int refusals = 0;
        std::optional<Time> started;  // when the app was started for this
        Time next{0};                 // when to do something again
        Time gaveUpAt{0};
    };

    void begin(Job& job, Time now);
    void take(const FinishedGif::Result& result, Time now);
    void reach(Job& job, Time now);
    void end(bool isDone, std::optional<SaveFailure> why, Time now);

    Setup setup_;
    FinishedGif& gif_;
    App& app_;
    Clip appHas_;  // the clip whose GIF the app has at setup_.saved
    std::optional<Clip> refused_;  // what the app has but couldn't save yet
    std::deque<Job> jobs_;         // the first one is being done
    bool keepsLeft_ = false;
    std::shared_ptr<int> alive_ = std::make_shared<int>();
};

}  // namespace snip::recorder::editor
