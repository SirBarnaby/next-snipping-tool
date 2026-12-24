#include "Check.h"
#include "recorder/LineLayout.h"
#include "theme/AccentLine.h"

#include <cstdint>
#include <map>
#include <utility>

using namespace snip::recorder;
using snip::Rect;
using snip::look::Color;
using snip::look::DoubleOutline;
using snip::look::rgb;

namespace {

constexpr Rect Screen{-400, -300, 0, 0};  // left of the first one
constexpr Color Accent = rgb(0x0078D7);

// Every pixel that the windows draw. No pixel may be drawn twice, or be left as it was.
std::map<std::pair<int, int>, Color> drawn(const Rect& area, unsigned dpi) {
    std::map<std::pair<int, int>, Color> pixels;
    for (const LineSide& side : layOutLine(area, Screen, dpi, Accent)) {
        CHECK(side.window.intersected(Screen) == side.window);
        CHECK(side.window.intersected(area).empty());
        std::int64_t covered = 0;
        for (const LineSide::Strip& strip : side.strips) {
            const Rect place = strip.place.moved(side.window.left, side.window.top);
            CHECK(place.intersected(side.window) == place);
            covered += std::int64_t{place.width()} * place.height();
            for (int y = place.top; y < place.bottom; ++y) {
                for (int x = place.left; x < place.right; ++x) {
                    CHECK(pixels.emplace(std::pair(x, y), strip.color).second);
                }
            }
        }
        CHECK(covered == std::int64_t{side.window.width()} * side.window.height());
    }
    return pixels;
}

void surroundsTheArea() {
    constexpr Rect Area{-300, -200, -260, -180};
    for (const unsigned dpi : {96U, 192U, 288U}) {
        const int width = static_cast<int>(dpi / 96);
        const auto pixels = drawn(Area, dpi);
        const int side = DoubleOutline::wholeWidth(width);  // the edges are as thin at every scaling
        CHECK(pixels.size() ==
              static_cast<std::size_t>((Area.width() + 2 * side) * (Area.height() + 2 * side) - Area.width() * Area.height()));
        // From the area outwards: white, the accent, black. Also in the corners.
        for (const auto& [x, y] : {std::pair(-280, Area.top - 1), std::pair(Area.left - 1, -190),
                                   std::pair(Area.right, -190), std::pair(-280, Area.bottom),
                                   std::pair(Area.left - 1, Area.top - 1)}) {
            CHECK(pixels.at({x, y}) == DoubleOutline::InnerColor);
        }
        CHECK(pixels.at({-280, Area.top - 2}) == Accent && pixels.at({-280, Area.top - width - 1}) == Accent);
        CHECK(pixels.at({Area.left - width - 1, Area.top - width - 1}) == Accent);
        CHECK(pixels.at({-280, Area.top - side}) == DoubleOutline::OuterColor);
        CHECK(pixels.at({Area.right + side - 1, Area.bottom + side - 1}) == DoubleOutline::OuterColor);
    }
}

void endsAtTheEdgeOfTheScreen() {
    CHECK(layOutLine(Screen, Screen, 96, Accent).empty());
    const auto corner = layOutLine({-400, -300, -300, -200}, Screen, 96, Accent);
    CHECK(corner.size() == 2);  // below and on the right
    (void)drawn({-400, -300, -300, -200}, 96);
    (void)drawn({-399, -100, -1, 0}, 192);  // part of the line fits
}

}  // namespace

int main() {
    surroundsTheArea();
    endsAtTheEdgeOfTheScreen();
    return snip::test::checkResult();
}
