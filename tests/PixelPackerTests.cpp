// The packed form of a recording's pixels: nothing is lost, and each pixel takes as little as it can.

#include "Check.h"
#include "recorder/PixelPacker.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

using namespace snip::recorder;

namespace {

using Pixels = std::vector<std::uint32_t>;  // 0xAARRGGBB, as on the screen
using Bytes = std::vector<std::byte>;

Bytes packed(const Pixels& pixels) {
    Bytes out(3, std::byte{0xAB});  // what was in there before must be gone
    packPixels(std::as_bytes(std::span(pixels)), out);
    return out;
}

// Whether it can be unpacked again, and takes exactly its bytes.
bool comesBack(const Pixels& pixels, const Bytes& from) {
    Pixels again(pixels.size());
    Bytes roomy = from;
    roomy.resize(from.size() + MostBytesPerPixel);
    unpackPixels(roomy.data(), std::as_writable_bytes(std::span(again)));
    return packedSize(from, pixels.size()) == from.size() &&
           std::ranges::equal(pixels, again, [](std::uint32_t was, std::uint32_t is) { return (was | 0xFF000000) == is; });
}

constexpr std::uint32_t colorOf(int red, int green, int blue) {
    return static_cast<std::uint32_t>((red & 0xFF) << 16 | (green & 0xFF) << 8 | (blue & 0xFF));
}

// From one color to every one around it. The limits are where a step just fits and just doesn't.
void takesTheShortestStep() {
    for (const int from : {0, 100, 255}) {  // from the ends it goes over them, to the other side
        for (int red = -45; red <= 45; ++red) {
            for (int green = -35; green <= 35; ++green) {
                for (const int blue : {green - 9, green - 8, green + 7, green + 8, -3, -2, 1, 2}) {
                    const Pixels both{colorOf(from, from, from), colorOf(from + red, from + green, from + blue)};
                    if (both[0] == both[1]) {
                        continue;
                    }
                    const auto isWithin = [](int step, int least, int most) { return step >= least && step <= most; };
                    const bool isSmall = isWithin(red, -2, 1) && isWithin(green, -2, 1) && isWithin(blue, -2, 1);
                    const bool isLarger = isWithin(green, -32, 31) && isWithin(red - green, -8, 7) && isWithin(blue - green, -8, 7);
                    // Black counts as seen from the start.
                    const std::size_t first = packed({both[0]}).size();
                    const std::size_t second = both[1] == 0 || isSmall ? 1 : isLarger ? 2 : 4;
                    const Bytes bytes = packed(both);
                    CHECK(bytes.size() == first + second);
                    CHECK(comesBack(both, bytes));
                }
            }
        }
    }
}

void takesAByteForWhatItHasSeen() {
    const Pixels colors{0xFF102030, 0xFFC0A081, 0xFF102030, 0xFFC0A081, 0xFF102030};
    const Bytes bytes = packed(colors);
    CHECK(bytes.size() == 4 + 4 + 3);
    CHECK(comesBack(colors, bytes));
}

void takesAByteForARun() {
    for (const std::size_t length : {1U, 61U, 62U, 63U, 64U, 124U, 125U, 4096U}) {
        const Pixels same(length + 1, 0xFF405060);
        const Bytes bytes = packed(same);
        CHECK(bytes.size() == 4 + (length + 61) / 62);
        CHECK(comesBack(same, bytes));
    }
    CHECK(packed({}).empty());
}

// The alpha of a screen means nothing.
void takesNoNoticeOfTheAlpha() {
    CHECK(packed({0x00123456, 0x80123456, 0xFF123457}) == packed({0xFF123456, 0xFF123456, 0x12123457}));
}

// Much of everything, one after the other
void losesNothing() {
    std::mt19937 numbers(11);
    for (int round = 0; round < 3000; ++round) {
        Pixels pixels(1 + numbers() % 400);
        auto color = static_cast<std::uint32_t>(numbers());
        auto kind = numbers() % 4;
        for (std::uint32_t& pixel : pixels) {
            kind = numbers() % 20 == 0 ? numbers() % 4 : kind;
            const auto stepped = [&](int most) {
                const auto one = [&](int shift) { return static_cast<int>(color >> shift & 0xFF) + static_cast<int>(numbers() % 9) * most / 4 - most; };
                return colorOf(one(16), one(8), one(0));
            };
            color = kind == 0 ? color : kind == 1 ? static_cast<std::uint32_t>(numbers()) : stepped(kind == 2 ? 2 : 20);
            pixel = color;
        }
        const Bytes bytes = packed(pixels);
        CHECK(bytes.size() <= pixels.size() * MostBytesPerPixel);
        CHECK(comesBack(pixels, bytes));
    }
}

}  // namespace

int main() {
    takesTheShortestStep();
    takesAByteForWhatItHasSeen();
    takesAByteForARun();
    takesNoNoticeOfTheAlpha();
    losesNothing();
    return snip::test::checkResult();
}
