#pragma once

#include "marks/Grip.h"
#include "marks/Mark.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace snip::marks {

enum class Tool : std::uint8_t { Choose, Words, Pen, Highlighter, Line, Arrow, Box, Ellipse, Step, Blur, Dim, Photo };
inline constexpr std::size_t Tools = 12;

// The one that made it. Another picture is added and not drawn, so that tool is only its name.
[[nodiscard]] Tool toolOf(const Mark& mark) noexcept;
// The same mark in another look. A line by hand gets a tip of another size.
[[nodiscard]] Mark restyled(Mark mark, const Style& style);

// The tip of a pen or a highlighter that is so wide.
[[nodiscard]] Pen penOf(Tool tool, int width) noexcept;

inline constexpr int FarNudge = 10;  // with an arrow key and Shift, instead of one pixel

// What a person does with marks: makes them, chooses them, drags them, writes. A window shows it, and the
// picture with its history belongs to somebody else again.
class MarkHand {
public:
    struct Doors {
        std::function<Rect()> picture;
        std::function<Marks()> marks;  // those that lie on the picture now
        // These are new, or take the place of those with their numbers. Several nudges in a row are one step.
        std::function<void(Marks marks, bool isNudge)> put;
        std::function<void(const std::vector<MarkId>& ids)> remove;
        std::function<MarkId()> newId;
        std::function<Mark(Mark mark)> measured;  // words, with the room that they take
        // Nobody can see it there, so nobody can take hold of it. May be left out.
        std::function<bool(MarkId id, double x, double y)> isHidden = {};
    };

    explicit MarkHand(Doors doors);

    [[nodiscard]] Tool tool() const noexcept { return tool_; }
    // What is chosen stays so only with Choose.
    void use(Tool tool);
    // How the next one looks that this tool makes.
    [[nodiscard]] const Style& style(Tool tool) const noexcept { return styles_[static_cast<std::size_t>(tool)]; }
    void setStyle(Tool tool, const Style& style) noexcept { styles_[static_cast<std::size_t>(tool)] = style; }

    // ---- The pointer, in pixels of the picture ----

    // `pixel` is how large one of the window is there, and `reach` how far from it something still counts.
    // With `extends` more are chosen than before, or fewer.
    void press(const InkSpot& at, double pixel, double reach, bool extends);
    // All the places where it has been since the last time, in order. At least one.
    void move(std::span<const InkSpot> spots, bool isEven);
    void move(const InkSpot& at, bool isEven) { move(std::span(&at, 1), isEven); }
    void release(bool counts);
    [[nodiscard]] bool isBusy() const noexcept { return isDown_; }
    // Twice at the same place: writes in the words that are there. False if there are none.
    bool write(double x, double y, double reach);
    // In those that are chosen, if there is only one mark and it is words.
    bool writeInChosen();

    // What is being made or dragged, as it is right now. The window shows these, and not what the picture
    // has under their numbers. A number of 0 is for one that isn't there yet.
    [[nodiscard]] const Marks& held() const noexcept { return held_; }
    // What a press there would take hold of. Nothing if it would begin something new.
    [[nodiscard]] std::optional<Grip> gripAt(double x, double y, double reach) const;

    // ---- Words: whoever writes does it in a box of the window ----

    // Null if nobody writes. The picture shows these no more.
    [[nodiscard]] const Mark* writing() const noexcept { return writing_ ? &*writing_ : nullptr; }
    [[nodiscard]] Mark written(std::wstring_view text) const;  // what it would become now
    // Whether something would be lost or changed.
    [[nodiscard]] bool isChanged(std::wstring_view text) const;
    void endWriting(std::wstring_view text);
    void restyleWriting(const Style& style);

    // ---- Those that are chosen ----

    [[nodiscard]] std::vector<MarkId> chosen() const;  // only those that are there
    [[nodiscard]] Marks chosenMarks() const;
    void choose(std::vector<MarkId> ids);
    // What a menu there is about: the one in front, and the others that are chosen if it is one of them. Lets go
    // of all of them if there is none.
    void chooseAt(double x, double y, double reach);
    void letGo() noexcept { chosen_.clear(); }
    // The next one, or the one before, from back to front. False behind the last one.
    bool chooseNext(bool isForward);
    void nudge(int right, int down);
    void removeChosen();
    // Copies, which are chosen then. One that would lie exactly over the same thing goes a little aside.
    void add(Marks marks);

private:
    [[nodiscard]] bool isChosen(MarkId id) const noexcept;
    [[nodiscard]] std::optional<Grip> gripOf(const Marks& all, double x, double y, double reach) const;
    // The one of them in front that shows there. Null if there is none.
    [[nodiscard]] const Mark* inFront(const Marks& marks, double x, double y, double reach, bool onlyWords = false) const;
    // The same for the tool. The one for words finds them also under something else, say a line of the highlighter.
    [[nodiscard]] const Mark* forTool(const Marks& marks, double x, double y, double reach) const {
        return inFront(marks, x, y, reach, tool_ == Tool::Words);
    }
    // Whether the tool takes hold of what is there, and not only of those that are chosen.
    [[nodiscard]] bool takesAny() const noexcept { return tool_ == Tool::Choose || tool_ == Tool::Words; }
    void begin(const InkSpot& at);
    void drag(int right, int down, bool isEven);
    void finish(bool isClick);
    // How far they can go to each side, so that some of them stays in the picture.
    struct Way {
        Point least;
        Point most;
    };
    [[nodiscard]] Way wayOf(const Marks& marks) const;
    [[nodiscard]] Point keptInside(const Marks& marks, int right, int down) const;

    Doors doors_;
    Tool tool_ = Tool::Choose;
    std::array<Style, Tools> styles_;
    std::vector<MarkId> chosen_;
    std::optional<Mark> writing_;  // as it was, or empty words for new ones

    bool isDown_ = false;
    InkSpot from_;
    InkSpot at_;
    double pixel_ = 1;
    double reach_ = 0;
    bool extends_ = false;
    std::optional<MarkId> leaves_;  // those that are chosen, when the button is let go
    std::optional<Grip> grip_;
    Marks before_;  // those that are dragged
    std::vector<InkSpot> spots_;
    Marks held_;
};

}  // namespace snip::marks
