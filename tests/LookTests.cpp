#include "Check.h"
#include "theme/AccentLine.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <vector>

using snip::Point;
using snip::Rect;
using namespace snip::look;

namespace {

// The brightest thing there is on the dimmed screen.
constexpr int DimmedWhite = 255 - Dim.alpha;

Color gray(int level) {
    const auto value = static_cast<std::uint8_t>(level);
    return {value, value, value};
}

// The best that line and edge do together on the background that suits them least.
double worstContrast(Color accent, int brightestBackground) {
    double worst = 21;
    for (int level = 0; level <= brightestBackground; ++level) {
        const Color background = gray(level);
        worst = std::min(worst, std::max(contrast(accent, background), contrast(edgeBeside(accent), background)));
    }
    return worst;
}

void linesShowOnTheDimmedScreen() {
    double worst = 21;
    double worstUndimmed = 21;
    for (int red = 0; red <= 255; red += 15) {
        for (int green = 0; green <= 255; green += 15) {
            for (int blue = 0; blue <= 255; blue += 15) {
                const Color accent{static_cast<std::uint8_t>(red), static_cast<std::uint8_t>(green),
                                   static_cast<std::uint8_t>(blue)};
                worst = std::min(worst, worstContrast(accent, DimmedWhite));
                worstUndimmed = std::min(worstUndimmed, worstContrast(accent, 255));
            }
        }
    }
    std::printf("least contrast of a line for any accent: %.2f dimmed, %.2f not dimmed\n", worst, worstUndimmed);
    CHECK(worst >= 3.0);
    const Color windowsBlue = rgb(0x0078D7);
    std::printf("Windows' own blue: %.2f dimmed, %.2f not dimmed\n", worstContrast(windowsBlue, DimmedWhite),
                worstContrast(windowsBlue, 255));
}

void bothEdgesShowAnywhere() {
    double worst = 21;
    for (int level = 0; level <= 255; ++level) {
        worst = std::min(worst, std::max(contrast(DoubleOutline::InnerColor, gray(level)),
                                         contrast(DoubleOutline::OuterColor, gray(level))));
    }
    std::printf("least contrast with both edges on any gray: %.2f\n", worst);
    CHECK(worst >= 4.5);
}

void picksTheEdge() {
    CHECK(edgeBeside(rgb(0x0078D7)) == rgb(0xFFFFFF));
    CHECK(edgeBeside(rgb(0xEA005E)) == rgb(0xFFFFFF));
    CHECK(edgeBeside(rgb(0xFFB900)) == rgb(0x000000));  // Windows' yellow gold
}

// Frames around an area, from the inside out, without gaps, overlaps or a pixel inside it.
void checkFrames(const Rect& area, int wholeWidth, const std::vector<std::array<Rect, 4>>& frames) {
    std::vector<Rect> parts;
    for (const auto& frame : frames) {
        parts.insert(parts.end(), frame.begin(), frame.end());
    }
    int pixels = 0;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        CHECK(parts[i].intersected(area).empty());
        pixels += parts[i].width() * parts[i].height();
        for (std::size_t other = i + 1; other < parts.size(); ++other) {
            CHECK(parts[i].intersected(parts[other]).empty());
        }
    }
    const int side = area.width() + 2 * wholeWidth;
    CHECK(pixels == side * side - area.width() * area.height());
}

void drawsAroundAndNeverInside() {
    const Rect area{100, 100, 500, 500};
    for (const int width : {1, 2, 3}) {
        const Outline single = outlineAround(area, width);
        checkFrames(area, width + 1, {single.line, single.edge});
        const DoubleOutline both = doubleOutlineAround(area, width);
        checkFrames(area, DoubleOutline::wholeWidth(width), {both.inner, both.line, both.outer});
        CHECK(both.inner[0].bottom == area.top && both.line[0].bottom == both.inner[0].top);
        // Only the line gets wider, or its edges would look stronger than the line itself.
        CHECK(single.line[0].height() == width && single.edge[0].height() == 1);
        CHECK(both.line[0].height() == width && both.inner[0].height() == 1 && both.outer[0].height() == 1);
    }
}

void scales() {
    CHECK(scaled(48, 96) == 48);
    CHECK(scaled(48, 144) == 72);
    CHECK(scaled(1, 120) == 1);
    CHECK(scaled(1, 192) == 2);
    CHECK(scaled(1, 288) == 3);
    CHECK(scaled(0, 144) == 0);
}

void staysReadable() {
    const AccentShades shades;
    CHECK(readable(rgb(0x0078D7), shades, rgb(0x000000)) == shades.lighter[0] && readable(rgb(0x0078D7), shades, rgb(0xFFFFFF)) == rgb(0x0078D7));
    CHECK(readable(rgb(0x00188F), shades, rgb(0x000000)) == shades.lighter[0]);  // too dark on black
    CHECK(readable(rgb(0xFFB900), shades, rgb(0xFFFFFF)) == shades.darker[0]);   // too light on white
}

}  // namespace

int main() {
    staysReadable();
    linesShowOnTheDimmedScreen();
    bothEdgesShowAnywhere();
    picksTheEdge();
    drawsAroundAndNeverInside();
    scales();
    return snip::test::checkResult();
}
