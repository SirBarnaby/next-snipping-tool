#include "Check.h"
#include "GifSamples.h"
#include "recorder/Resizer.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>

using namespace snip::test;
using snip::Image;
using snip::recorder::Resizer;

namespace {

Image resized(const Image& from, std::uint32_t width, std::uint32_t height) {
    Image to(width, height);
    Resizer(from.width(), from.height(), width, height).resize(from, to);
    return to;
}

void keepsPlainColorsExact() {
    for (const Rgb color : {0x000000U, 0xFFFFFFU, 0x0178D7U, 0xF3F3F3U}) {
        const Image from = plain(157, 91, color);
        for (std::uint32_t width = 1; width <= 157; width += 13) {
            const std::uint32_t height = width * 90 / 157 + 1;
            CHECK(sameColors(resized(from, width, height), plain(width, height, color)));
        }
    }
}

void changesNothingAtFullSize() {
    Random random(1);
    const Image from = paint(40, 30, [&](auto, auto) { return random.color(); });
    CHECK(sameColors(resized(from, 40, 30), from));
}

void keepsThingsInPlace() {
    // A ramp stays a ramp, so nothing moves by part of a pixel.
    const Image from = paint(512, 8, [](std::uint32_t x, auto) { return x / 2; });
    for (const std::uint32_t width : {384U, 256U, 200U, 128U}) {
        const Image to = resized(from, width, 4);
        for (std::uint32_t x = 4; x < width - 4; ++x) {
            const double expected = ((x + 0.5) * 512 / width - 0.75) / 2;
            CHECK(std::abs(static_cast<double>(colorAt(to, x)) - expected) <= 1);
        }
    }
}

void looksTheSameFromEverySide() {
    Random random(2);
    const Image from = paint(60, 44, [&](auto, auto) { return random.below(256) * 0x10101; });
    const Image mirrored = paint(60, 44, [&](std::uint32_t x, std::uint32_t y) {
        return colorAt(from, std::size_t{43 - y} * 60 + 59 - x);
    });
    const Image to = resized(from, 45, 33);
    const Image back = resized(mirrored, 45, 33);
    CHECK(largestStep(to, paint(45, 33, [&](std::uint32_t x, std::uint32_t y) {
        return colorAt(back, std::size_t{32 - y} * 45 + 44 - x);
    })) <= 1);
}

void refusesToEnlarge() {
    CHECK(throws<std::invalid_argument>([] { Resizer(10, 10, 11, 10); }));
    CHECK(throws<std::invalid_argument>([] { Resizer(10, 10, 10, 0); }));
}

}  // namespace

int main() {
    keepsPlainColorsExact();
    changesNothingAtFullSize();
    keepsThingsInPlace();
    looksTheSameFromEverySide();
    refusesToEnlarge();
    return checkResult();
}
