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
    enum class Answer { Save, DontSave, Cancel };
    enum class Trouble {
        CouldNotSave,
        CouldNotCopy,
    };
    struct Problem {
        Trouble what{};
        std::optional<SaveFailure> why;  // if anybody knows
    };

    // What it needs. Each is called on the thread of the window.
    struct Doors {
        // Draws the sheet into a file in the app's own folder and closes it.
        std::function<std::variant<std::wstring, SaveFailure>(const Sheet& sheet)> write;
        std::function<void(const std::wstring& file)> remove;  // nobody took it
        // Whether the app is there, and whether it has taken the message.
        std::function<bool()> isAppThere;
        std::function<bool(const link::Message& message)> send;
        std::function<void()> startApp;  // it is there a little later, or not
        std::function<void()> askToSave;  // the answer goes to answered()
        std::function<void()> end;
    };

    // `snip` is the number that the app gave, `saved` the file that the snip has, if any.
    DrawLife(Drawing& drawing, std::uint64_t snip, link::Message::Saved saved, Doors doors);

    // ---- the person
    void save(Time now);
    void copy(Time now);
    void close();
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

private:
    // On its way to the app.
    struct Waiting {
        link::Message message;
        Sheet sheet;
        std::optional<Time> started;  // when the app was started for it
    };

    // The app has it and will answer.
    struct Asked {
        link::Message::What what{};
        Sheet sheet;
    };

    // Takes out the oldest of this kind, and everything before it, which the app has passed over.
    [[nodiscard]] std::optional<Sheet> answeredSheet(link::Message::What what);
    void ask(link::Message::What what, Time now);
    void reach(Time now);
    void fail(link::Message::What what, std::optional<SaveFailure> why);

    Drawing& drawing_;
    std::uint64_t snip_;
    link::Message::Saved saved_;
    Doors doors_;
    std::optional<Waiting> waiting_;
    std::deque<Asked> asked_;  // the oldest first, as the app deals with them
    std::optional<Problem> problem_;
    bool endsWhenTaken_ = false;
};

}  // namespace snip::draw
