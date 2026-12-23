#include "Check.h"
#include "theme/AccentLine.h"

#include <algorithm>
#include <cstdio>
#include <vector>

using snip::Point;
using snip::Rect;
using namespace snip::look;

namespace {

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
                worst = std::min(worst, worstContrast(accent, 102));  // white under a 60% dim
                worstUndimmed = std::min(worstUndimmed, worstContrast(accent, 255));
            }
        }
    }
    std::printf("least contrast of a line for any accent: %.2f dimmed, %.2f not dimmed\n", worst, worstUndimmed);
    CHECK(worst >= 3.0);
    const Color windowsBlue = rgb(0x0078D7);
    std::printf("Windows' own blue: %.2f dimmed, %.2f not dimmed\n", worstContrast(windowsBlue, 102),
                worstContrast(windowsBlue, 255));
}

void picksTheEdge() {
    CHECK(edgeBeside(rgb(0x0078D7)) == rgb(0xFFFFFF));
    CHECK(edgeBeside(rgb(0xEA005E)) == rgb(0xFFFFFF));
    CHECK(edgeBeside(rgb(0xFFB900)) == rgb(0x000000));  // Windows' yellow gold
}

void drawsAroundAndNeverInside() {
    const Rect area{100, 100, 500, 500};
    for (const int width : {1, 2, 3}) {
        const Outline outline = outlineAround(area, width);
        std::vector<Rect> parts(outline.line.begin(), outline.line.end());
        parts.insert(parts.end(), outline.edge.begin(), outline.edge.end());
        int pixels = 0;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            CHECK(parts[i].intersected(area).empty());
            pixels += parts[i].width() * parts[i].height();
            for (std::size_t other = i + 1; other < parts.size(); ++other) {
                CHECK(parts[i].intersected(parts[other]).empty());
            }
        }
        const int side = 400 + 4 * width;
        CHECK(pixels == side * side - 400 * 400);  // no gap either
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

}  // namespace

int main() {
    linesShowOnTheDimmedScreen();
    picksTheEdge();
    drawsAroundAndNeverInside();
    scales();
    return snip::test::checkResult();
}
