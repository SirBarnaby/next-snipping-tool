#pragma once

#include <array>
#include <chrono>
#include <vector>

// How things move and fade: every length and every curve in one place. Most are Windows' own, read from the
// files of its snipping tool and its notifications on build 19045. Nothing moves if WindowsLook::animations is
// off, and nothing ever waits for a motion: keys and the mouse count from the first moment.
namespace snip::motion {

using Length = std::chrono::milliseconds;
using Since = std::chrono::duration<double, std::milli>;  // how long it has been going on

// How far something has come once this part of its time is over, both from 0 to 1. A Bezier curve from 0, 0 to
// 1, 1 with these two points, as in Windows' own files. By itself it is a straight line.
struct Curve {
    double x1 = 0;
    double y1 = 0;
    double x2 = 1;
    double y2 = 1;

    friend bool operator==(const Curve&, const Curve&) = default;
};
[[nodiscard]] double at(const Curve& curve, double part) noexcept;

// A value on its way to another one, and maybe on from there. One that waits first goes to where it is already.
struct Step {
    Length until{};  // from the very beginning
    double value = 0;
    Curve curve;

    friend bool operator==(const Step&, const Step&) = default;
};
struct Path {
    double from = 0;
    Step first;
    Step second;  // may be left out

    friend bool operator==(const Path&, const Path&) = default;

    [[nodiscard]] constexpr Length lasts() const noexcept { return second.until > first.until ? second.until : first.until; }
    [[nodiscard]] constexpr double to() const noexcept { return second.until > first.until ? second.value : first.value; }
    // The same way from where something is just now, because it was still moving.
    [[nodiscard]] constexpr Path startingAt(double value) const noexcept {
        Path path = *this;
        path.from = value;
        // It waits where it is, and not where it would have been.
        path.first.value = first.value == from && second.until > first.until ? value : first.value;
        return path;
    }
    // Or there at once, if nothing is to move.
    [[nodiscard]] constexpr Path onlyIf(bool moves) const noexcept { return moves ? *this : Path{to(), {Length{}, to()}}; }
    // In other units, such as pixels instead of parts of the way.
    [[nodiscard]] constexpr Path times(double factor) const noexcept {
        Path path = *this;
        path.from *= factor;
        path.first.value *= factor;
        path.second.value *= factor;
        return path;
    }
};
[[nodiscard]] double at(const Path& path, Since since) noexcept;

// No motion at all: there at once, and there it stays.
[[nodiscard]] constexpr Path staysAt(double value) noexcept {
    return {value, {Length{}, value}};
}

// A value that goes from one place to the next, and is asked where it is now and then. Any clock will do, as
// long as it is always the same one.
class Moving {
public:
    // From where the path begins. If it is still on its way, it goes on from wherever it is, so that nothing jumps.
    // Gives back the path that it really takes.
    const Path& go(const Path& path, Since now) noexcept;
    [[nodiscard]] double at(Since now) const noexcept { return motion::at(path_, now - began_); }
    [[nodiscard]] bool isMoving(Since now) const noexcept { return now - began_ < path_.lasts(); }

private:
    Path path_;
    Since began_{};
};

// The same path in the form in which Windows' compositor takes it: a + b t + c t^2 + d t^3, with t in seconds
// from where the piece begins. The pieces follow each other without a gap, up to path.lasts().
struct Piece {
    double begins = 0;  // in seconds
    std::array<double, 4> factors{};
};
[[nodiscard]] std::vector<Piece> piecesOf(const Path& path);

// Windows begins with its next redraw, so whatever it moves arrives a little later than its path says.
inline constexpr Length UntilItBegins(50);

inline constexpr Curve Slowing{0.1, 0.9, 0.2, 1};  // there almost at once, and then gently to its place
inline constexpr Curve Gathering{1, 0, 0.45, 1};   // slow to start, for what leaves

// The dimmed screen. 1 is all of the dimming, and all of the way between the toolbar's place and the edge of the
// screen above it.
namespace view {
inline constexpr Path DimmingComes{0, {Length(350), 1}};
inline constexpr Path DimmingGoes{1, {Length(200), 0}};
inline constexpr Path DimmingGoesForFullScreen{1, {Length(50), 0}};
inline constexpr Path EdgeGoes{1, {Length(100), 0}};  // of the area
inline constexpr Path ToolbarComes{-1, {Length(350), 0, Slowing}};
inline constexpr Path ToolbarGoes{0, {Length(250), -1, Gathering}};
inline constexpr Path ToolbarIsSolid{1, {Length(100), 1}};  // from the start, unless it was just fading
inline constexpr Path ToolbarFades{1, {Length(250), 0}};    // as the view is closed
inline constexpr Path ToolbarFadesForArea{1, {Length(50), 1}, {Length(250), 0}};  // as an area is begun
// All of the screen lights up for a moment when it is snipped as a whole.
inline constexpr Path Flash{0, {Length(167), 0.4, {0.1, 0, 0.2, 1}}, {Length(300), 0, {0.21, 0, 0, 1}}};
inline constexpr Path FlashEdge{0, {Length(167), 1, {0.06, 0, 0, 1}}, {Length(300), 0, {0.06, 0, 0, 1}}};
}  // namespace view

// The card with a snip on it.
namespace card {
// 1 is all of the way between its place and beyond the edge of the screen. It is solid all the time, as Windows'
// own notification is on film. How that comes isn't in its files, so this is read from there.
inline constexpr Path Comes{1, {Length(430), 0, Slowing}};
inline constexpr Path Goes{0, {Length(1000), 1, Slowing}};

// The strips with everything that can be pressed. 1 is all of them, and 0 the picture alone with its label.
inline constexpr Path StripsCome{0, {Length(167), 1}};
inline constexpr Path StripsGo{1, {Length(167), 0}};

// When it is pressed and clicked. It turns around its middle, in degrees.
inline constexpr Length Sways(200);      // there, and as long back again, both evenly
inline constexpr Length LeastPress(120);  // ours: a quick tap is answered too, and goes on so long before it turns back
inline constexpr double Tilt = 9;    // its upper or lower edge goes back
inline constexpr double Turn = 6;    // and its left or right one
inline constexpr double SeenFrom = 999;  // so many pixels away, at 100%
inline constexpr double Middle = 0.98;   // ours: pressed there, all of it goes back a little
inline constexpr Path ClickedShrinks{1, {Length(300), 0.8, Slowing}};
inline constexpr Path ClickedFades{1, {Length(300), 0, {0.9, 0.1, 1, 0.2}}};
// Pushed aside, but not far enough to go. Windows' own is back with one jump, which looks like a mistake.
inline constexpr Path SwipeReturns{1, {Length(200), 0, Slowing}};
}  // namespace card

// Ours: whatever tells somebody new about the app, by itself. As fast as the strips on the card. Where it is in the way,
// it goes at once.
namespace hint {
inline constexpr Path Comes{0, {Length(167), 1}};
inline constexpr Path Goes{1, {Length(167), 0}};
}  // namespace hint

// A pin that is closed, and its shadow with it. Windows 10 closes its own windows like this, which it doesn't do for
// one without a caption. Its curves aren't in any file, so these are read from film and hit it to about a hundredth.
namespace pin {
inline constexpr Path Shrinks{1, {Length(200), 0.94, {0.42, 0, 0.58, 1}}};
inline constexpr Path Fades{1, {Length(200), 0, {0.61, 1, 0.88, 1}}};
}  // namespace pin

// The snip is on the clipboard, in Easy mode: the icon of the button turns into a check mark and back, and a light
// veil lies over the snip and all around it. All from the press on, as in Windows' own app.
namespace copied {
inline constexpr Length IconIsGone(133);
inline constexpr Length CheckIsLargest(267);
inline constexpr Length CheckIsThere(333);
inline constexpr Length CheckGoes(1167);
inline constexpr Length CheckIsGone(1300);
inline constexpr Length IconIsBack(1433);
inline constexpr double IconShrinks = 0.273;
inline constexpr double CheckBegins = 0.385;
inline constexpr double CheckLargest = 1.146;
inline constexpr Length VeilGoes(300);
inline constexpr Length VeilIsGone(500);
}  // namespace copied

}  // namespace snip::motion
