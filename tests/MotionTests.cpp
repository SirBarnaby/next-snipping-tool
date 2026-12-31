#include "Check.h"
#include "theme/Motion.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>

using namespace snip;
using namespace snip::motion;

namespace {

bool isNear(double a, double b, double by = 1e-6) {
    return std::abs(a - b) <= by;
}

void followsWindowsCurves() {
    // A straight line, and its ends whatever the curve
    CHECK(isNear(at(Curve{}, 0.25), 0.25) && isNear(at(Curve{}, 1), 1));
    for (const Curve& curve : {Slowing, Gathering, view::Flash.first.curve, view::Flash.second.curve}) {
        CHECK(at(curve, 0) == 0 && at(curve, 1) == 1 && at(curve, -1) == 0 && at(curve, 2) == 1);
        for (int i = 1; i <= 100; ++i) {
            CHECK(at(curve, i / 100.0) >= at(curve, (i - 1) / 100.0));  // never back again
        }
    }
    // In the middle of the curve's own measure: three eighths of each point, and one eighth
    CHECK(isNear(at(Slowing, 0.375 * 0.1 + 0.375 * 0.2 + 0.125), 0.375 * 0.9 + 0.375 + 0.125));
    CHECK(isNear(at(Gathering, 0.375 + 0.375 * 0.45 + 0.125), 0.375 + 0.125));
    CHECK(at(Slowing, 0.2) > 0.7 && at(Gathering, 0.5) < 0.3);
}

void goesFromStepToStep() {
    using view::Flash;
    using view::ToolbarFadesForArea;
    CHECK(isNear(at(view::DimmingComes, Since(0)), 0) && isNear(at(view::DimmingComes, Since(175)), 0.5));
    CHECK(isNear(at(view::DimmingComes, Since(350)), 1) && isNear(at(view::DimmingComes, Since(9000)), 1));
    CHECK(view::DimmingComes.lasts() == Length(350) && view::DimmingComes.to() == 1);
    CHECK(isNear(at(ToolbarFadesForArea, Since(49)), 1) && isNear(at(ToolbarFadesForArea, Since(150)), 0.5));
    CHECK(ToolbarFadesForArea.lasts() == Length(250) && ToolbarFadesForArea.to() == 0);
    CHECK(isNear(at(Flash, Since(0)), 0) && isNear(at(Flash, Since(167)), 0.4) && isNear(at(Flash, Since(300)), 0));
}

// What is still on its way turns back from where it is.
void turnsBack() {
    const Path back = view::DimmingGoes.startingAt(0.3);
    CHECK(isNear(at(back, Since(0)), 0.3) && isNear(at(back, Since(100)), 0.15) && isNear(at(back, Since(200)), 0));
    const Path waits = view::ToolbarFadesForArea.startingAt(0.5);
    CHECK(isNear(at(waits, Since(50)), 0.5) && isNear(at(waits, Since(150)), 0.25) && isNear(at(waits, Since(250)), 0));
    const Path lights = view::Flash.startingAt(0.1);
    CHECK(isNear(at(lights, Since(0)), 0.1) && isNear(at(lights, Since(167)), 0.4));
    const Path pixels = view::ToolbarComes.times(49);
    CHECK(isNear(at(pixels, Since(0)), -49) && isNear(at(pixels, Since(350)), 0));
}

void goesOnFromWhereItIs() {
    Moving value;
    CHECK(!value.isMoving(Since(5)) && value.at(Since(5)) == 0);
    CHECK(value.go(view::DimmingComes, Since(1000)) == view::DimmingComes && value.isMoving(Since(1349)) && !value.isMoving(Since(1350)));
    CHECK(isNear(value.at(Since(1175)), 0.5) && isNear(value.at(Since(5000)), 1));
    // Turned back halfway, and then once more
    CHECK(isNear(value.go(view::DimmingGoes, Since(1175)).from, 0.5) && isNear(value.at(Since(1375)), 0));
    value.go(view::DimmingComes, Since(1275));
    CHECK(isNear(value.at(Since(1275)), 0.25) && isNear(value.at(Since(1625)), 1));
    // It has come to its place, so the next way begins where it says.
    value.go(view::ToolbarComes, Since(2000));
    CHECK(isNear(value.at(Since(2000)), -1));
    // Without animations it is there at once, also in the middle of a way.
    CHECK(value.go(staysAt(0.7), Since(2100)) == staysAt(0.7) && value.at(Since(2100)) == 0.7 && !value.isMoving(Since(2100)));
}

// Windows' compositor goes the same way.
void isTheSameInPieces() {
    for (const Path& path : {view::DimmingComes, view::ToolbarComes, view::ToolbarGoes, view::ToolbarFadesForArea, view::Flash, view::FlashEdge,
                             view::ToolbarComes.times(-200), view::ToolbarGoes.startingAt(-0.7), card::ClickedShrinks, card::ClickedFades,
                             card::ClickedFades.startingAt(0.6), pin::Shrinks, pin::Fades}) {
        // The last tenth of a millisecond of this one goes straight down, which no piece can.
        const double most = path.first.curve == card::ClickedFades.first.curve ? 0.02 : 0.004;
        const auto [low, high] = std::minmax({path.from, path.first.value, path.second.until > path.first.until ? path.second.value : path.from});
        const auto pieces = piecesOf(path);
        const double size = std::abs(path.from) + std::abs(path.first.value) + std::abs(path.second.value);
        CHECK(!pieces.empty() && pieces.front().begins == 0);
        for (auto next = std::next(pieces.begin()); next != pieces.end(); ++next) {
            CHECK(next->begins > std::prev(next)->begins);
        }
        const double lasts = std::chrono::duration<double>(path.lasts()).count();
        auto piece = pieces.begin();
        for (int i = 0; i <= 1000; ++i) {
            const double time = lasts * i / 1000;
            while (std::next(piece) != pieces.end() && std::next(piece)->begins <= time) {
                ++piece;
            }
            const double t = time - piece->begins;
            const auto& [a, b, c, d] = piece->factors;
            const double value = a + t * (b + t * (c + t * d));
            CHECK(isNear(value, at(path, Since(time * 1000)), most * size));
            CHECK(value >= low - 1e-6 * size && value <= high + 1e-6 * size);
        }
    }
    // One that lasts no time at all has none.
    CHECK(piecesOf(staysAt(0.4)).empty() && at(staysAt(0.4), Since(0)) == 0.4 && staysAt(0.4).lasts() == Length{});
}

}  // namespace

int main() {
    followsWindowsCurves();
    goesFromStepToStep();
    turnsBack();
    goesOnFromWhereItIs();
    isTheSameInPieces();
    return test::checkResult();
}
