#include "Check.h"
#include "GifSamples.h"
#include "recorder/Resizer.h"

#include <algorithm>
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
    Resizer({from.width(), from.height()}, {width, height}).resize(from, to, 0, from.height());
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
        return colorAt(from, 59 - x, 43 - y);
    });
    const Image to = resized(from, 45, 33);
    const Image back = resized(mirrored, 45, 33);
    CHECK(largestStep(to, paint(45, 33, [&](std::uint32_t x, std::uint32_t y) {
        return colorAt(back, 44 - x, 32 - y);
    })) <= 1);
}

// Between two pixels it goes from one color to the other, and never past them.
void enlarges() {
    const Image from = paint(40, 4, [](std::uint32_t x, auto) { return x * 6; });
    const Image to = resized(from, 100, 10);
    for (std::uint32_t x = 0; x < 100; ++x) {
        const double expected = std::clamp(((x + 0.5) * 0.4 - 0.5) * 6, 0.0, 39.0 * 6);
        CHECK(std::abs(static_cast<double>(colorAt(to, x, 5)) - expected) <= 1);
    }
}

void keepsPixelsWhole() {
    Random random(3);
    const Image from = paint(12, 9, [&](auto, auto) { return random.color(); });
    const auto sharp = [&](std::uint32_t width, std::uint32_t height) {
        Image to(width, height);
        Resizer({12, 9}, {width, height}, true).resize(from, to, 0, 9);
        return to;
    };
    CHECK(sameColors(sharp(36, 27), paint(36, 27, [&](std::uint32_t x, std::uint32_t y) { return colorAt(from, x / 3, y / 3); })));
    CHECK(sameColors(sharp(4, 3), paint(4, 3, [&](std::uint32_t x, std::uint32_t y) { return colorAt(from, x * 3 + 1, y * 3 + 1); })));
}

// Only the rows that can differ, and all of those.
void makesOnlyWhatIsNew() {
    Random random(4);
    for (const std::uint32_t height : {30U, 60U, 150U}) {
        for (const bool isSharp : {false, true}) {
            Image from = paint(8, 60, [&](auto, auto) { return random.color(); });
            Resizer resizer({8, 60}, {8, height}, isSharp);
            Image to(8, height);
            resizer.resize(from, to, 0, 60);
            for (std::uint32_t y = 20; y < 23; ++y) {
                setColor(from, 3, y, random.color());
            }
            const auto made = resizer.resize(from, to, 20, 23);
            CHECK(made.height() < height / 3);
            Image whole(8, height);
            Resizer({8, 60}, {8, height}, isSharp).resize(from, whole, 0, 60);
            CHECK(sameColors(to, whole));
        }
    }
}

// What isn't there leaves no color behind, and nothing gets brighter than its alpha allows.
void keepsAlpha() {
    Image from(40, 10);
    for (std::uint32_t y = 0; y < 10; ++y) {
        std::ranges::fill(from.row(y).first(20 * Image::BytesPerPixel), std::byte{0xFF});
    }
    for (const std::uint32_t width : {13U, 40U, 97U}) {
        Resizer resizer({40, 10}, {width, 10});
        resizer.keepAlpha();
        Image to(width, 10);
        resizer.resize(from, to, 0, 10);
        const auto row = to.row(5);
        for (std::size_t i = 0; i < row.size(); i += Image::BytesPerPixel) {
            CHECK(row[i] <= row[i + 3] && row[i] == row[i + 1] && row[i] == row[i + 2]);
        }
        CHECK(row[3] == std::byte{0xFF} && row.back() == std::byte{0});
    }
}

void refusesNoSize() {
    CHECK(throws<std::invalid_argument>([] { Resizer({10, 10}, {10, 0}); }));
    CHECK(throws<std::invalid_argument>([] { Resizer({0, 10}, {10, 10}); }));
}

}  // namespace

int main() {
    keepsPlainColorsExact();
    changesNothingAtFullSize();
    keepsThingsInPlace();
    looksTheSameFromEverySide();
    enlarges();
    keepsPixelsWhole();
    makesOnlyWhatIsNew();
    keepsAlpha();
    refusesNoSize();
    return checkResult();
}
