#include "theme/WindowsEdge.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <numbers>
#include <string_view>
#include <utility>

namespace snip::look {

namespace {

// Read from Windows' own tool, over black: from five pixels outside the line to seven inside it.
struct Measured {
    static constexpr int Outside = 5;
    static constexpr int Inside = 7;
    int percent;
    std::array<std::string_view, Outside + 1 + Inside> rows;  // two digits for each pixel
};
constexpr Measured All[] = {
    {.percent = 100,
     .rows = {"00000000000000000000000000",
              "00000000000000000000000000",
              "00000001010202020202020202",
              "00000103070E12131313131313",
              "000001071A323F403F3E3E3E3E",
              "0000020E32FFFFFFFFFFFFFFFF",
              "000002123FFF644B403E3E3E3E",
              "000002133FFF4B241513131313",
              "000002133EFF40150402020202",
              "000002133EFF3E130200000000",
              "000002133EFF3E130200000000",
              "000002133EFF3E130200000000",
              "000002133EFF3E130200000000"}},
    {.percent = 125,
     .rows = {"00000000000000000000000000",
              "00000000000000010100000000",
              "00000001020203040403030303",
              "000001040B13191B1B1A1A1A1A",
              "0000020B1F3544484644434343",
              "0000021234FFFFFFFFFFFFFFFF",
              "0000031943FFB6938984838383",
              "0000031A45FF93523B312F2E2E",
              "0000031942FF873A1F14111010",
              "0000031941FF82301408050404",
              "0000031941FF812E1105020101",
              "0000031941FF812D1004010000",
              "0000031941FF812D1004010000"}},
    {.percent = 150,
     .rows = {"00000000000000000000000000",
              "00000001010102020202020202",
              "0000010306090C0D0D0C0C0C0C",
              "000103060E161D1F201F1F1F1F",
              "0001060E233546484847464646",
              "0001081534FFFFFFFFFFFFFFFF",
              "00020B1C45FFDFBCB7B3B2B1B1",
              "00020C1E46FFBA645445424040",
              "00020C1F46FFB5513B28252322",
              "00020C1E43FFAF4025100C0A09",
              "00020C1E43FFAE3C200B070504",
              "00020C1E42FFAD3A1E08040201",
              "00020C1E42FFAD391D07030100"}},
    {.percent = 175,
     .rows = {"00000000010101010101010101",
              "00000101020203030303030303",
              "00010305090D10121313131313",
              "0001050A131B22252726262626",
              "01020913253443464746454444",
              "01020D1B34FFFFFFFFFFFFFFFF",
              "0103112342FFF6D9D7D6D4D4D4",
              "0103122546FFD96050463E3D3C",
              "0103132747FFD750392B211F1E",
              "0103132646FFD5462B1C110F0E",
              "0103132644FFD43E2111060403",
              "0103132644FFD43D1F0F040201",
              "0103132644FFD43C1E0E030100"}},
};

constexpr int digit(char letter) noexcept { return letter <= '9' ? letter - '0' : letter - 'A' + 10; }

// How much of a pixel lies beyond a line, from 0 to 1.
double covered(double line, int pixel) noexcept { return std::clamp(pixel + 1 - line, 0.0, 1.0); }

// What Windows does is a line as wide as the scaling, and the same line blurred. This comes within 9 of 255
// of what was measured from 200 to 350%. Below that Windows' blur is rougher, so that was read instead.
WindowsEdge drawnEdge(double scale) {
    const double blur = 1.05 * scale;
    const auto blurred = [&](double line, int pixel) { return std::erfc((line - pixel - 0.5) / (blur * std::numbers::sqrt2)) / 2; };
    const int reach = static_cast<int>(std::ceil(4 * scale));
    WindowsEdge edge{.outside = reach, .inside = reach + static_cast<int>(scale), .corner = {}};
    for (int y = -edge.outside; y <= edge.inside; ++y) {
        for (int x = -edge.outside; x <= edge.inside; ++x) {
            const double line = covered(0, x) * covered(0, y) - covered(scale, x) * covered(scale, y);
            const double glow = blurred(0, x) * blurred(0, y) - blurred(scale, x) * blurred(scale, y);
            edge.corner.push_back(static_cast<std::uint8_t>(std::lround(255 * (line + (1 - line) * glow))));
        }
    }
    return edge;
}

}  // namespace

WindowsEdge windowsEdge(int percent) {
    const auto* const known = std::ranges::find(All, percent, &Measured::percent);
    if (known == std::end(All)) {
        return drawnEdge(std::max(percent, 100) / 100.0);
    }
    WindowsEdge edge{.outside = Measured::Outside, .inside = Measured::Inside, .corner = {}};
    for (const std::string_view row : known->rows) {
        for (std::size_t i = 0; i < row.size(); i += 2) {
            edge.corner.push_back(static_cast<std::uint8_t>(digit(row[i]) * 16 + digit(row[i + 1])));
        }
    }
    return edge;
}

std::array<EdgePart, 8> windowsEdgeAround(const Rect& area, const WindowsEdge& edge) noexcept {
    const int before = edge.outside;
    const int after = edge.inside + 1;
    // The last pixel of the left and of the upper half, and one more.
    const int middleX = area.left + area.width() / 2 + 1;
    const int middleY = area.top + area.height() / 2 + 1;
    const Rect all{area.left - before, area.top - before, area.right + 1 + before, area.bottom + 1 + before};
    const auto across = [&](bool isRight) { return isRight ? std::pair{area.right + 1 - after, area.right + 1 + before} : std::pair{area.left - before, area.left + after}; };
    const auto down = [&](bool isBottom) { return isBottom ? std::pair{area.bottom + 1 - after, area.bottom + 1 + before} : std::pair{area.top - before, area.top + after}; };
    const std::pair between{std::pair{area.left + after, area.right + 1 - after}, std::pair{area.top + after, area.bottom + 1 - after}};
    std::array<EdgePart, 8> parts{};
    std::size_t next = 0;
    for (const bool isBottom : {false, true}) {
        for (const bool isRight : {false, true}) {
            const auto [left, right] = across(isRight);
            const auto [top, bottom] = down(isBottom);
            const Rect half{isRight ? middleX : all.left, isBottom ? middleY : all.top, isRight ? all.right : middleX, isBottom ? all.bottom : middleY};
            const Rect place{left, top, right, bottom};
            parts[next++] = {.place = place, .shown = place.intersected(half), .isRight = isRight, .isBottom = isBottom};
        }
    }
    for (const bool isLast : {false, true}) {  // above and below, and then left and right
        const auto [top, bottom] = down(isLast);
        const Rect half{all.left, isLast ? middleY : all.top, all.right, isLast ? all.bottom : middleY};
        const Rect place{between.first.first, top, between.first.second, bottom};
        parts[next++] = {.place = place, .shown = place.empty() ? Rect{} : place.intersected(half), .isRight = false, .isBottom = isLast};
    }
    for (const bool isLast : {false, true}) {
        const auto [left, right] = across(isLast);
        const Rect half{isLast ? middleX : all.left, all.top, isLast ? all.right : middleX, all.bottom};
        const Rect place{left, between.second.first, right, between.second.second};
        parts[next++] = {.place = place, .shown = place.empty() ? Rect{} : place.intersected(half), .isRight = isLast, .isBottom = false};
    }
    return parts;
}

}  // namespace snip::look
