#include "theme/Motion.h"

#include <algorithm>
#include <cmath>

namespace snip::motion {

namespace {

// One side of a curve that begins at 0 and ends at 1, for its own measure `s` from 0 to 1.
double along(double first, double second, double s) noexcept {
    const double rest = 1 - s;
    return 3 * rest * rest * s * first + 3 * rest * s * s * second + s * s * s;
}

double steepness(double first, double second, double s) noexcept {
    const double rest = 1 - s;
    return 3 * rest * rest * first + 6 * rest * s * (second - first) + 3 * s * s * (1 - second);
}

double seconds(Length length) noexcept {
    return std::chrono::duration<double>(length).count();
}

// How fast the curve rises there. At its very ends that can only be seen from close by.
double speedAt(const Curve& curve, double s) noexcept {
    constexpr double Near = 1e-4;
    const double from = std::max(s - Near, 0.0);
    const double to = std::min(s + Near, 1.0);
    if (const double sideways = steepness(curve.x1, curve.x2, s); sideways > Near) {
        return steepness(curve.y1, curve.y2, s) / sideways;
    }
    const double wide = along(curve.x1, curve.x2, to) - along(curve.x1, curve.x2, from);
    return (along(curve.y1, curve.y2, to) - along(curve.y1, curve.y2, from)) / std::max(wide, 1e-9);
}

void add(std::vector<Piece>& pieces, double begins, double lasts, double from, const Step& step) {
    if (lasts <= 0) {
        return;
    }
    const double way = step.value - from;
    if (step.curve == Curve{} || way == 0) {
        pieces.push_back({.begins = begins, .factors = {from, way / lasts, 0, 0}});
        return;
    }
    // So many that nobody could tell them from the curve itself, which MotionTests makes sure of.
    constexpr int Parts = 16;
    const Curve& curve = step.curve;
    for (int i = 0; i < Parts; ++i) {
        const double s = static_cast<double>(i) / Parts;
        const double next = static_cast<double>(i + 1) / Parts;
        const double start = along(curve.x1, curve.x2, s) * lasts;
        const double wide = along(curve.x1, curve.x2, next) * lasts - start;
        const double value = from + way * along(curve.y1, curve.y2, s);
        const double rise = way * (along(curve.y1, curve.y2, next) - along(curve.y1, curve.y2, s));
        // Where the curve stands upright its speed has no end, and a piece as fast as that would shoot far beyond.
        // Up to three times its own rise it stays between its two ends.
        const double most = 3 * std::abs(rise / wide);
        const double speed = std::clamp(speedAt(curve, s) * way / lasts, -most, most);
        const double nextSpeed = std::clamp(speedAt(curve, next) * way / lasts, -most, most);
        // Goes through both ends, as fast there as the curve does.
        pieces.push_back({.begins = begins + start,
                          .factors = {value, speed, (3 * rise / wide - 2 * speed - nextSpeed) / wide,
                                      (speed + nextSpeed - 2 * rise / wide) / (wide * wide)}});
    }
}

}  // namespace

double at(const Curve& curve, double part) noexcept {
    if (part <= 0 || part >= 1 || curve == Curve{}) {
        return std::clamp(part, 0.0, 1.0);
    }
    // Where on the curve that time is. It only ever goes on in time, so halving finds it.
    double from = 0;
    double to = 1;
    for (int i = 0; i < 40; ++i) {
        const double middle = (from + to) / 2;
        (along(curve.x1, curve.x2, middle) < part ? from : to) = middle;
    }
    return along(curve.y1, curve.y2, (from + to) / 2);
}

double at(const Path& path, Since since) noexcept {
    const auto on = [&](double from, Length begins, const Step& step) {
        const Since lasts = step.until - begins;
        return from + (step.value - from) * at(step.curve, lasts.count() <= 0 ? 1 : (since - begins) / lasts);
    };
    if (since < path.first.until || path.second.until <= path.first.until) {
        return on(path.from, Length{}, path.first);
    }
    return on(path.first.value, path.first.until, path.second);
}

const Path& Moving::go(const Path& path, Since now) noexcept {
    path_ = isMoving(now) && path.lasts() > Length{} ? path.startingAt(at(now)) : path;
    began_ = now;
    return path_;
}

std::vector<Piece> piecesOf(const Path& path) {
    std::vector<Piece> pieces;
    const double middle = seconds(path.first.until);
    add(pieces, 0, middle, path.from, path.first);
    add(pieces, middle, seconds(path.second.until) - middle, path.first.value, path.second);
    return pieces;
}

}  // namespace snip::motion
