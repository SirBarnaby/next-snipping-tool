// What GifJourney looks at in a GIF: the clip's clock, which must never be read wrong, and the place of the
// pointer. All of it in memory.

#include "Check.h"

#include "../probes/MovingClip.h"

#include <chrono>
#include <cstdint>
#include <optional>

using namespace std::chrono_literals;
using namespace probe;

namespace {

// The arrow's shape, as Windows draws it: black around white, with its tip there.
void drawArrow(Image& image, int x, int y) {
    for (int row = 0; row < 19; ++row) {
        const int width = row < 12 ? row + 1 : std::max(0, 7 - (row - 12));
        for (int column = 0; column < width; ++column) {
            const bool isEdge = column == 0 || column == width - 1;
            const int left = x + column;
            const int top = y + row;
            if (left >= 0 && top >= 0 && left < static_cast<int>(image.width()) && top < static_cast<int>(image.height())) {
                fill(image, {left, top, left + 1, top + 1}, isEdge ? 0x000000 : 0xFFFFFF);
            }
        }
    }
}

void readsTheClock() {
    const Image photo = photoForClip();
    Image picture(ClipWidth, ClipHeight);
    for (const std::uint32_t hundredths : {0U, 1U, 0x8000U, 0xFFFFU, 65227U, 0x12345U}) {
        paintClip(picture, 0, 0, photo, 3, hundredths * 10ms);
        const ClockReading reading = readClock(picture, 0, 0);
        CHECK(reading.hundredths == (hundredths & 0xFFFF) && reading.largestError == 0);
    }
    fill(picture, {0, 0, ClipWidth, ClipHeight}, 0x000000);
    CHECK(!readClock(picture, 0, 0).hundredths);
}

// The pointer goes over it, everywhere. That may make it unreadable, but never something else.
void isNeverReadWrong() {
    const Image photo = photoForClip();
    Image clean(ClipWidth, ClipHeight);
    paintClip(clean, 0, 0, photo, 3, 65227 * 10ms);
    int unread = 0;
    int all = 0;
    for (int y = -18; y < Square; ++y) {
        for (int x = -11; x < ClockWidth; ++x) {
            Image picture = clean;
            drawArrow(picture, x, y);
            const auto read = readClock(picture, 0, 0).hundredths;
            CHECK(!read || *read == 65227);
            unread += read ? 0 : 1;
            ++all;
        }
    }
    std::printf("an arrow makes it unreadable at %d of %d places\n", unread, all);
    CHECK(unread == 0);

    // Larger things can cover whole squares.
    for (int square = 0; square < ClockSquares; ++square) {
        for (const std::uint32_t color : {0x000000U, 0xFFFFFFU, 0x808080U}) {
            Image picture = clean;
            fill(picture, {square * Square, 0, (square + 1) * Square, Square}, color);
            const auto read = readClock(picture, 0, 0).hundredths;
            CHECK(!read || *read == 65227);
        }
    }
}

void knowsWhereAShapeIs() {
    const Rect arrow = placeOfShape(LoadCursorW(nullptr, IDC_ARROW));
    const Rect text = placeOfShape(LoadCursorW(nullptr, IDC_IBEAM));
    std::printf("the arrow is at %d, %d and %d x %d large, the one for text at %d, %d and %d x %d large\n", arrow.left, arrow.top,
                arrow.width(), arrow.height(), text.left, text.top, text.width(), text.height());
    // The mouse is at the tip of the one, and about in the middle of the other.
    CHECK(std::abs(arrow.left) <= 2 && std::abs(arrow.top) <= 2 && arrow.width() >= 8 && arrow.height() >= 12);
    CHECK(text.left <= 0 && text.right > 0 && text.top < -4 && text.bottom > 4);
    CHECK(std::abs(text.top + text.bottom) <= text.height() / 2);
    CHECK(placeOfShape(nullptr).empty());
}

}  // namespace

int main() {
    readsTheClock();
    isNeverReadWrong();
    knowsWhereAShapeIs();
    return snip::test::checkResult();
}
