#include "theme/WindowsEdge.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string_view>
#include <utility>

namespace snip::look {

namespace {

struct Measured {
    int percent;
    std::array<std::string_view, WindowsEdge::Side> rows;  // two digits for each pixel
};
// Read from Windows' own tool, over a bright color inside and a dimmed one outside.
constexpr Measured All[] = {
    {.percent = 100,
     .rows = {"00000000000000000000000000",
              "00000000000000000000000000",
              "00000001010202020202020202",
              "00000103070E13131313131313",
              "000001071A323F403F3E3E3E3E",
              "0000020E32FFFFFFFFFFFFFFFF",
              "000002133FFF644B403E3E3E3E",
              "000002133FFF4B241513131313",
              "000002133EFF40150402020202",
              "000002133EFF3E130200000000",
              "000002133EFF3E130200000000",
              "000002133EFF3E130200000000",
              "000002133EFF3E130200000000"}},
    {.percent = 150,
     .rows = {"00000000000000000000000000",
              "00000001010102020202020202",
              "0000010306080B0C0C0C0C0C0C",
              "000103060E151C1E1F1E1E1E1E",
              "0001060E223444454543424242",
              "0001081534FFFFFFFFFFFFFFFF",
              "00020B1C44FFDEB8B4AFAEAEAC",
              "00020C1E45FFB8604E3F3C3A39",
              "00020C1F45FFB44E3724201E1D",
              "00020C1E43FFAF3F240E0A0808",
              "00020C1E42FFAE3C200A060403",
              "00020C1E42FFAC3A1E08040201",
              "00020C1E42FFAC391D08030100"}},
    {.percent = 200,
     .rows = {"00000000010101010101010101",
              "00000101020203030303030303",
              "00010204070A0D0F1010101010",
              "000104080F161D202222222222",
              "010208101F2C393E403F3F3F3F",
              "01020B182EFFFFFFFFFFFFFFFF",
              "010310203DFFF5DAD8D7D6D5D5",
              "0103112444FFDA6459514B4A49",
              "0103132647FFD85A473C333130",
              "0103132746FFD64D34271D1B1A",
              "0103132746FFD54227160C0A09",
              "0103132645FFD43F2112080504",
              "0103132644FFD43D1F0F040201"}},
};

constexpr int digit(char letter) noexcept { return letter <= '9' ? letter - '0' : letter - 'A' + 10; }

constexpr int valueOf(const Measured& measured, std::size_t row, std::size_t column) noexcept {
    return digit(measured.rows[row][2 * column]) * 16 + digit(measured.rows[row][2 * column + 1]);
}

}  // namespace

WindowsEdge windowsEdge(int percent) {
    // Between two that were measured it is between them. Beyond the last one hardly anything changes.
    const auto* const next = std::ranges::find_if(All, [&](const Measured& each) { return each.percent >= percent; });
    const Measured& above = next == std::end(All) ? *std::prev(next) : *next;
    const Measured& below = next == std::begin(All) || next == std::end(All) ? above : *std::prev(next);
    const int distance = std::max(1, above.percent - below.percent);
    const int part = std::clamp(percent - below.percent, 0, distance);
    WindowsEdge edge{};
    for (std::size_t row = 0; row < edge.corner.size(); ++row) {
        for (std::size_t column = 0; column < edge.corner.size(); ++column) {
            const int from = valueOf(below, row, column);
            edge.corner[row][column] = static_cast<std::uint8_t>(from + (valueOf(above, row, column) - from) * part / distance);
        }
    }
    return edge;
}

std::array<EdgePart, 8> windowsEdgeAround(const Rect& area) noexcept {
    constexpr int Before = WindowsEdge::Outside;
    constexpr int After = WindowsEdge::Inside + 1;
    // The last pixel of the left and of the upper half, and one more.
    const int middleX = area.left + area.width() / 2 + 1;
    const int middleY = area.top + area.height() / 2 + 1;
    const Rect all{area.left - Before, area.top - Before, area.right + 1 + Before, area.bottom + 1 + Before};
    const auto across = [&](bool isRight) { return isRight ? std::pair{area.right + 1 - After, area.right + 1 + Before} : std::pair{area.left - Before, area.left + After}; };
    const auto down = [&](bool isBottom) { return isBottom ? std::pair{area.bottom + 1 - After, area.bottom + 1 + Before} : std::pair{area.top - Before, area.top + After}; };
    const std::pair between{std::pair{area.left + After, area.right + 1 - After}, std::pair{area.top + After, area.bottom + 1 - After}};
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
