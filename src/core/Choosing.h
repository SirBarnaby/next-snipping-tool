#pragma once

#include "core/Rect.h"
#include "core/SnipKeys.h"

#include <optional>
#include <span>
#include <vector>

namespace snip {

enum class SnipKind { Rectangle, Freeform, Window, FullScreen };

// A window that can be snipped, with the part of it that people see. The list has them from the
// front to the back.
struct SnipWindow {
    Rect area;
};

// One that was taken, to take it again. Only a freeform snip has a line.
struct TakenArea {
    Rect area;
    std::vector<Point> line;

    friend bool operator==(const TakenArea&, const TakenArea&) = default;
};

// Choosing what to snip: with the mouse, a pen, a finger or the arrow keys. It draws nothing and
// asks Windows nothing. It is told what happens and says what is chosen.
class Choosing {
public:
    enum class State { Open, Done, Closed };

    // `screens` are the areas of all screens on the desktop, `windows` those that can be snipped.
    Choosing(SnipKind kind, std::vector<Rect> screens, std::vector<SnipWindow> windows, Point pointer);

    void setKind(SnipKind kind) noexcept;
    [[nodiscard]] SnipKind kind() const noexcept { return kind_; }

    void moveTo(Point at);
    void press();
    void release();
    void leave() noexcept { state_ = State::Closed; }  // the right button, or Esc
    // Takes this one at once. Only the part of it that a screen shows, since a screen may be gone or
    // smaller by now. Without any it changes nothing.
    void takeAgain(const TakenArea& last);
    // The arrow keys, Enter and Space, and Esc. Others are for the toolbar and the folders. True
    // if the pointer has to follow to pointer().
    bool act(KeyAction::Kind action, bool isRepeat);

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] Point pointer() const noexcept { return pointer_; }
    [[nodiscard]] bool isDrawing() const noexcept { return start_.has_value(); }
    // What would be snipped now, or nothing. When it is done, this is it.
    [[nodiscard]] std::optional<Rect> area() const noexcept;
    // The line of a freeform snip so far.
    [[nodiscard]] std::span<const Point> line() const noexcept { return line_; }

private:
    [[nodiscard]] Rect screenAt(Point at) const noexcept;
    [[nodiscard]] Point ontoScreens(Point at) const noexcept;
    [[nodiscard]] Rect drawn() const noexcept;
    void finish() noexcept;

    SnipKind kind_;
    std::vector<Rect> screens_;
    std::vector<SnipWindow> windows_;
    Point pointer_;
    std::optional<Point> start_;
    std::vector<Point> line_;
    std::optional<Rect> again_;
    int steps_ = 0;  // how often an arrow key has repeated
    State state_ = State::Open;
};

}  // namespace snip
