#pragma once

#include "core/Image.h"
#include "core/Rect.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// What a person puts on a picture: lines by hand, arrows, boxes, circles, words, numbers and other pictures. The
// same for snips and GIFs. It stays what it is, so it can be changed as long as the picture is being edited. All
// places are in pixels of the picture.
namespace snip::marks {

using MarkId = std::uint32_t;  // never used twice for one picture, so that undoing finds it again

struct Size {
    int width = 0;
    int height = 0;

    friend bool operator==(const Size&, const Size&) = default;
};

struct Style {
    std::uint32_t color = 0;            // 0xRRGGBB, of the line or the words
    std::optional<std::uint32_t> fill;  // of a box or an ellipse, and what words stand on
    int opacity = 100;                  // in percent
    int width = 4;                      // of the line, or the size of the font
    int corner = 0;                     // how round those of a box are

    friend bool operator==(const Style&, const Style&) = default;
};

// ---- Lines by hand, with everything that Windows' own ink knows about one ----

struct InkSpot {
    float x = 0;
    float y = 0;
    float pressure = 0.5f;
    float tiltX = 0;
    float tiltY = 0;
    std::uint64_t time = 0;
};

struct Pen {
    enum class Kind : std::uint8_t { Pen, Pencil, Highlighter };
    // How the tip lies, as the two columns of a matrix.
    struct Tilt {
        float across1 = 1;
        float across2 = 0;
        float down1 = 0;
        float down2 = 1;

        friend bool operator==(const Tilt&, const Tilt&) = default;
    };

    Kind kind = Kind::Pen;
    bool isSquare = false;
    float width = 4;  // of the tip. That of Style isn't used
    float height = 4;
    Tilt tilt;
    bool isSmooth = true;
    bool ignoresPressure = false;
    bool ignoresTilt = true;
    float pencilOpacity = 1;

    friend bool operator==(const Pen&, const Pen&) = default;
};

// Where a spot goes: x * across + y * down + by.
struct Shift {
    float acrossX = 1;
    float acrossY = 0;
    float downX = 0;
    float downY = 1;
    float byX = 0;
    float byY = 0;

    friend bool operator==(const Shift&, const Shift&) = default;
};

// The spots never change. Moving a line or making it larger only changes where they go, and that
// doesn't make it any thicker.
struct Ink {
    std::shared_ptr<const std::vector<InkSpot>> spots;
    Pen pen;
    Shift shift;

    friend bool operator==(const Ink&, const Ink&) = default;
};
[[nodiscard]] Ink inkOf(std::vector<InkSpot> spots, const Pen& pen, const Shift& shift = {});

// ---- The others ----

struct Shape {
    // The last two are for what lies in their frame, and only snips have them: nobody can read it any more, or
    // it alone stays bright.
    enum class Kind : std::uint8_t { Line, Arrow, Box, Ellipse, Blur, Dim };

    Kind kind = Kind::Line;
    Point from;
    Point to;
    std::uint64_t chance = 0;  // where the pattern of a blur comes from, so that it looks the same each time

    friend bool operator==(const Shape&, const Shape&) = default;
};

struct Words {
    Point at;  // the upper left corner
    std::wstring text;
    int room = 0;  // how wide a line can be before it breaks
    Size taken;    // see MarkPainter::measured()

    friend bool operator==(const Words&, const Words&) = default;
};

// A number in a circle, for one thing after the other.
struct Step {
    Point at;  // the middle
    int number = 1;

    friend bool operator==(const Step&, const Step&) = default;
};

// Another picture, such as a logo. It is never changed itself, whatever its size becomes, so it can always get larger
// again. Its colors are multiplied by their alpha.
struct Photo {
    std::shared_ptr<const Image> picture;
    Rect place;     // that it fills
    int turns = 0;  // quarters to the right

    friend bool operator==(const Photo&, const Photo&) = default;
};

struct Mark {
    MarkId id = 0;
    Style style;
    std::variant<Ink, Shape, Words, Step, Photo> what;

    friend bool operator==(const Mark&, const Mark&) = default;
};

using Marks = std::vector<Mark>;  // from the back to the front
[[nodiscard]] std::vector<MarkId> idsOf(const Marks& marks);

[[nodiscard]] bool isBlur(const Mark& mark) noexcept;
[[nodiscard]] bool isDim(const Mark& mark) noexcept;

// ---- What they look like ----

struct Spot {
    float x = 0;
    float y = 0;
};

// Where another picture is before it turns around its middle, which is when its sides change places.
struct Upright {
    Spot middle;
    float width = 0;
    float height = 0;
};
[[nodiscard]] Upright uprightOf(const Photo& photo) noexcept;

[[nodiscard]] Spot shifted(const InkSpot& spot, const Shift& shift) noexcept;

// A line or an arrow, which has two ends and nothing inside.
[[nodiscard]] constexpr bool isStraight(const Shape& shape) noexcept { return shape.kind == Shape::Kind::Line || shape.kind == Shape::Kind::Arrow; }
// It changes the picture itself, and nothing of its own is painted.
[[nodiscard]] constexpr bool isEffect(const Shape& shape) noexcept { return shape.kind == Shape::Kind::Blur || shape.kind == Shape::Kind::Dim; }
// How far everything goes to the right and down, so that a line with an odd width lies in the middle of its
// pixels. Otherwise it would be blurred.
[[nodiscard]] constexpr float halfPixel(const Style& style) noexcept { return style.width % 2 == 0 ? 0.0f : 0.5f; }

// Without any length, or a box without any width or height: there is nothing to see and nothing to take hold of.
[[nodiscard]] constexpr bool isFlat(const Shape& shape) noexcept {
    const bool isOval = shape.kind == Shape::Kind::Ellipse;
    return shape.from == shape.to || (!isStraight(shape) && !isOval && (shape.from.x == shape.to.x || shape.from.y == shape.to.y));
}

// The points that the pen goes through. Nothing for an ellipse, or if there is nothing to see.
[[nodiscard]] std::vector<Spot> lineOf(const Shape& shape, double width);
// With Shift: a line in one of eight directions, and a box with equal sides.
[[nodiscard]] Point evenLine(Point from, Point to) noexcept;
[[nodiscard]] Point evenBox(Point from, Point to) noexcept;

// How far the circle of a step reaches from its middle.
[[nodiscard]] int reachOfStep(const Style& style) noexcept;
// The number in it is black or white, whatever can be read better there, and gets smaller with three digits.
[[nodiscard]] std::uint32_t numberColor(const Style& style) noexcept;
[[nodiscard]] int numberFont(const Step& step, const Style& style) noexcept;
// Digits lie lower than the middle of their line, by this much of their size.
constexpr float DigitsBelowMiddle = 0.064f;
// How round the corners of that place can be.
[[nodiscard]] float roundness(const Style& style, const Rect& place) noexcept;
// How much what words stand on is wider than they are, on both sides.
[[nodiscard]] int besideWords(const Style& style) noexcept;

[[nodiscard]] Rect frameOf(const Words& words) noexcept;
// What it is, without the width of its line. This is the frame that is dragged.
[[nodiscard]] Rect frameOf(const Mark& mark);
// Everything that it can touch.
[[nodiscard]] Rect touchedBy(const Mark& mark);

[[nodiscard]] Mark moved(Mark mark, int right, int down);
// As it is when the whole picture is turned to the right. Words and numbers stay upright, and other pictures turn too.
[[nodiscard]] Mark turned(Mark mark, int heightOfPicture);

}  // namespace snip::marks
