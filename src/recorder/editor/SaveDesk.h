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
    // The last one tells the app that a GIF couldn't be written, so that it can say so.
    enum class Task { Save, Copy, Complain };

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

    enum class Failure {
        Writing,   // there is no new GIF, or the app had no room for it
        Reaching,  // the app isn't there, or didn't take it
        Saving,    // the app has it and tries again by itself
    };
    struct Outcome {
        Task task = Task::Save;
        Clip clip;
        std::optional<Failure> failure;
        std::optional<SaveFailure> why;  // if anybody knows
    };

    // Good for as long as `open` is there.
    struct Offer {
        link::Message::Edited edited;
        std::shared_ptr<const void> open;
    };

    struct Setup {
        std::uint64_t recording = 0;  // its number
        Clip recorded;                // what the app has the GIF of
        link::Message::Saved saved;
        // That GIF breaks off, and `recorded` is what is there of it. Whatever is made of that must not take
        // its place.
        bool isPart = false;
        // Has something done on the thread of the desk, a little later. Comes from any thread.
        std::function<void(std::function<void()>)> later;
        // What the app gets with a GIF, so that Edit goes on from this clip the next time.
        std::function<Offer(const Clip& clip, std::uint64_t gifBytes, const std::vector<std::uint64_t>& frameBytes)> offer = {};
        // Whether everything goes into a folder. A GIF without a file is only on its way there then, and the
        // app knows where.
        std::function<bool()> hasFolder = {};
    };

    // `tell` hears how it went. A save that failed can still succeed afterwards, when the app has
    // tried again. Then it hears that too. All of these are used until this is destroyed.
    SaveDesk(Setup setup, FinishedGif& gif, App& app, std::function<void(const Outcome&)> tell);
    SaveDesk(const SaveDesk&) = delete;
    SaveDesk& operator=(const SaveDesk&) = delete;

    // For Task::Complain there is `why`.
    void ask(Task task, const Clip& clip, std::optional<SaveFailure> why = std::nullopt);
    // Saves it as this file, which is the one of this GIF from then on. The person has chosen it.
    void saveAs(const Clip& clip, const std::wstring& target);
    // An answer of the app.
    void hear(const link::Message& message);
    // Goes on with what is waiting. Call it again at the time it returns, if any.
    std::optional<Time> goOn(Time now);

    // Where the app has the GIF.
    [[nodiscard]] const link::Message::Saved& saved() const noexcept { return setup_.saved; }
    // It has a file, or will have one without anybody being asked.
    [[nodiscard]] bool hasPlace() const { return !target_.empty() || !setup_.saved.place.empty() || (setup_.hasFolder && setup_.hasFolder()); }
    [[nodiscard]] bool isBusy() const noexcept { return !jobs_.empty(); }
    // Whether that clip is on its way, and nothing newer that would be saved over it.
    [[nodiscard]] bool isSaving(const Clip& clip) const;
    [[nodiscard]] bool isSaving() const;
    // Whether nothing here is needed any more. A file that the app has taken is safe with it if it
    // doesn't say at once that it couldn't keep it.
    [[nodiscard]] bool isAllHandedOver() const noexcept;

    // Windows is shutting down. A GIF that is finished but not taken yet stays for the next start
    // of the app.
    void leaveWhatIsFinished() noexcept;

private:
    enum class State { New, Writing, Reaching, Waiting };
    struct Job {
        Task task;
        Clip clip;
        std::optional<SaveFailure> why;
        std::wstring target = {};  // empty if it goes where it is
        State state = State::New;
        std::shared_ptr<NewGif> file;  // null if the app has the GIF already
        std::wstring path;
        std::uint64_t bytes = 0;
        std::vector<std::uint64_t> frameBytes = {};
        int refusals = 0;
        std::optional<Time> started;  // when the app was started for this
        Time next{0};                 // when to do something again. At once, to begin with
        Time takenAt{0};
        bool isKept = false;  // the app would have said by now if it weren't
    };

    void add(Job job);
    void begin(Job& job);
    void take(const FinishedGif::Result& result);
    void reach(Job& job, Time now);
    void hearNo(Job& job, const link::Message& message);
    void end(std::optional<Failure> failure = std::nullopt, std::optional<SaveFailure> why = std::nullopt);
    void appHasNow(const Clip& clip, const link::Message::Saved& where);

    Setup setup_;
    FinishedGif& gif_;
    App& app_;
    std::function<void(const Outcome&)> tell_;
    std::optional<Clip> appHas_;  // the clip whose GIF the app has at setup_.saved
    std::optional<Clip> refused_;  // what the app has but couldn't save yet
    std::wstring target_;          // where it is to go, until the app says that it is there
    std::deque<Job> jobs_;         // the first one is being done
    std::shared_ptr<int> alive_ = std::make_shared<int>();
};

}  // namespace snip::recorder::editor
