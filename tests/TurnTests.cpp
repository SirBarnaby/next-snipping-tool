#include "Check.h"
#include "core/Turn.h"

#include <algorithm>
#include <climits>
#include <cstdint>

using snip::Point;
using snip::Rect;
using snip::Turn;
using snip::turned;

namespace {

constexpr std::int32_t Width = 7;
constexpr std::int32_t Height = 4;

// Where a pixel goes, one quarter after the other, so that the whole thing is counted another way.
Point turnedPixel(Point pixel, Turn turn) {
    std::int32_t height = Height;
    std::int32_t width = Width;
    for (int quarters = static_cast<int>(turn); quarters > 0; --quarters) {
        pixel = {height - 1 - pixel.y, pixel.x};
        std::swap(width, height);
    }
    return pixel;
}

void turnsAreasLikeTheirPixels() {
    for (const Turn turn : {Turn::None, Turn::Quarter, Turn::Half, Turn::ThreeQuarters}) {
        for (std::int32_t left = 0; left < Width; ++left) {
            for (std::int32_t top = 0; top < Height; ++top) {
                for (std::int32_t right = left + 1; right <= Width; ++right) {
                    for (std::int32_t bottom = top + 1; bottom <= Height; ++bottom) {
                        Rect wanted;
                        for (std::int32_t y = top; y < bottom; ++y) {
                            for (std::int32_t x = left; x < right; ++x) {
                                const Point at = turnedPixel({x, y}, turn);
                                wanted = wanted.united({at.x, at.y, at.x + 1, at.y + 1});
                            }
                        }
                        CHECK(turned({left, top, right, bottom}, turn, Width, Height) == wanted);
                    }
                }
            }
        }
    }
}

void knowsWhatLiesOnItsSide() {
    CHECK(liesOnItsSide(Turn::Quarter) && liesOnItsSide(Turn::ThreeQuarters));
    CHECK(!liesOnItsSide(Turn::None) && !liesOnItsSide(Turn::Half));
    // The whole picture stays the whole picture.
    CHECK((turned({0, 0, Width, Height}, Turn::Quarter, Width, Height) == Rect{0, 0, Height, Width}));
    CHECK((turned({0, 0, Width, Height}, Turn::Half, Width, Height) == Rect{0, 0, Width, Height}));
}

}  // namespace

int main() {
    turnsAreasLikeTheirPixels();
    knowsWhatLiesOnItsSide();
    return snip::test::checkResult();
}
