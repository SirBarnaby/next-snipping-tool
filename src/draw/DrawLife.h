#pragma once

#include "draw/Drawing.h"
#include "link/Message.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <variant>

namespace snip::draw {

// What becomes of a drawing: saving, copying, and closing the window. The window only makes the
// picture. The app alone decides where it goes and what is on the clipboard, by the same rules as
// for a GIF that was edited.
class DrawLife {
public:
    using Time = std::chrono::milliseconds;
    using Answer = SaveAnswer;
    enum class Trouble {
        CouldNotSave,
        CouldNotCopy,
        CouldNotPin,
    };
    struct Problem {
        Trouble what{};
        std::optional<SaveFailure> why;  // if anybody knows
    };

    // The file, or why there is none, if anybody knows.
    using Written = std::variant<std::wstring, std::optional<SaveFailure>>;

    // What it needs. Each is called on the thread of the window.
    struct Doors {
        // Draws the sheet into a file in the app's own folder and closes it.
        std::function<Written(const Sheet& sheet)> write;
        // The same, but nobody waits for it. The answer goes to hasWritten().
        std::function<void(const Sheet& sheet)> writeAside;
        std::function<void(const std::wstring& file)> remove;  // nobody took it
        // Whether the app is there, and whether it has taken the message.
        std::function<bool()> isAppThere;
        std::function<bool(const link::Message& message)> send;
        std::function<void()> startApp;  // it is there a little later, or not
        // Lets the person choose the file, and waits for that. `place` is the one that the snip has, if any.
        // It never throws.
        std::function<std::optional<std::wstring>(const std::wstring& place)> choosePlace;
        std::function<void()> askToSave;  // the answer goes to answered()
        std::function<void()> end;
        // Whether everything goes into a folder. A snip without a file is only on its way there then, and the
        // app knows where.
        std::function<bool()> hasFolder = {};
        std::function<void()> copied = {};  // the clipboard has it now, as the person wanted
    };

    // `snip` is the number that the app gave, `saved` the file that the snip has, if any.
    DrawLife(Drawing& drawing, std::uint64_t snip, link::Message::Saved saved, Doors doors);

    // ---- the person
    void save(Time now);    // asks for a place if it has none
    void saveAs(Time now);  // always asks
    void copy(Time now);
    // After a change, so that what is on the clipboard isn't the one from before. Something else there stays.
    void renewCopy();
    void hasWritten(const Written& written, Time now);
    void pin(Time now);
    // Asks first if anything would be lost. Then the window ends, or does this instead.
    void close(std::function<void()> then = {});
    void answered(Answer answer, Time now);
    void forgetProblem() { problem_.reset(); }

    // ---- the app. False if it isn't about this snip
    bool hear(const link::Message& message);

    // Goes on with what is waiting. Call it again at the time it returns, if any.
    std::optional<Time> goOn(Time now);

    [[nodiscard]] const std::optional<Problem>& problem() const noexcept { return problem_; }
    // The file that the snip has, for the window's name.
    [[nodiscard]] const std::wstring& place() const noexcept { return saved_.place; }
    // The app has yet to take something, or to say what became of it.
    [[nodiscard]] bool isBusy() const noexcept { return waiting_ || (!asked_.empty() && !problem_); }
    // Whether anything would be lost if the window were gone now.
    [[nodiscard]] bool hasUnsaved() const;

private:
    using What = link::Message::What;

    // On its way to the app.
    struct Waiting {
        link::Message message;
        Sheet sheet;
        std::optional<Time> started;  // when the app was started for it
    };

    // The app has it and will answer.
    struct Asked {
        What what{};
        Sheet sheet;
        bool hasFailed = false;  // the app keeps it and tries again
    };

    // Takes out the oldest of this kind, and what the app has passed over before it.
    [[nodiscard]] std::optional<Sheet> answeredSheet(What what);
    [[nodiscard]] bool hasPlace() const { return !target_.empty() || !saved_.place.empty() || (goesIntoFolder() && !hasFailed_); }
    [[nodiscard]] bool goesIntoFolder() const { return doors_.hasFolder && doors_.hasFolder(); }
    // False if the person thought better of it.
    [[nodiscard]] bool choosePlace();
    void ask(What what, Time now);
    void begin(What what, Time now);
    void reach(Time now);
    // Goes on with what was wished for meanwhile, and ends if that was all.
    void settle(Time now);
    void fail(What what, std::optional<SaveFailure> why);
    // Which of the two kinds of copy the app means. It deals with them in their order.
    [[nodiscard]] What copyAsked() const;
    [[nodiscard]] link::Message messageFor(What what) const;
    void finish();

    Drawing& drawing_;
    std::uint64_t snip_;
    link::Message::Saved saved_;
    std::wstring target_;  // where it is to go, until the app says that it is there
    bool isChoosing_ = false;
    bool hasFailed_ = false;  // the last time that it was to be saved
    Doors doors_;
    std::optional<Waiting> waiting_;
    Sheet copiedAs_;                 // as the app last got it for the clipboard, or as the snip came
    std::optional<Sheet> renewing_;  // is being written for the clipboard
    bool renewsAgain_ = false;       // more has changed since
    std::deque<What> wanted_;  // to do after that
    std::deque<Asked> asked_;  // the oldest first, as the app deals with them
    std::optional<Problem> problem_;
    // The window is to close once the app has everything.
    enum class Ending {
        No,
        WhenSafe,  // and it asks again if something has changed since
        Anyway,
    };
    Ending ending_ = Ending::No;
    std::function<void()> then_;  // instead of ending
};

}  // namespace snip::draw
