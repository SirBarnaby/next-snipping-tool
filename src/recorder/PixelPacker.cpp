#include "recorder/PixelPacker.h"

#include "core/Image.h"
#include "recorder/Color.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <utility>

namespace snip::recorder {
namespace {

// The upper two bits say what the lower six mean.
constexpr int Kind = 0xC0;
constexpr int Payload = 0x3F;
constexpr int SeenKind = 0x00;
constexpr int SmallStepKind = 0x40;
constexpr int LargerStepKind = 0x80;
constexpr int RunKind = 0xC0;
constexpr int WholeColor = 0xFE;  // takes the place of a run of 63
constexpr int LongestRun = 62;

// Colors seen shortly before, each at its seenPlace().
using SeenColors = std::array<Rgb, 64>;

constexpr std::size_t seenPlace(Rgb color) {
    return static_cast<std::size_t>(redOf(color) * 3 + greenOf(color) * 5 + blueOf(color) * 7) % 64;
}

// Steps wrap around, so 255 to 0 is one step up.
constexpr int stepBetween(int from, int to) { return static_cast<std::int8_t>(to - from); }
// Whether a number is at least 0 and has no more than so many bits.
constexpr bool fits(int number, int bits) { return static_cast<unsigned>(number) >> bits == 0; }

// What stands for one pixel or more. Its bytes are those of the number, from the lowest on.
struct Code {
    std::uint32_t bytes = 0;
    std::size_t length = 0;
};

// For a pixel that isn't like the one before. All that could stand for it is made, and which one is best
// looked up, because in a photo no processor can guess it, and a wrong guess takes longer than all of them.
Code codeFor(Rgb previous, Rgb color, std::size_t place, bool isSeen) {
    const int red = stepBetween(redOf(previous), redOf(color));
    const int green = stepBetween(greenOf(previous), greenOf(color));
    const int blue = stepBetween(blueOf(previous), blueOf(color));
    const int redBeside = red - green;
    const int blueBeside = blue - green;
    const bool isSmall = fits((red + 2) | (green + 2) | (blue + 2), 2);
    const bool isLarger = fits((green + 32) >> 2 | (redBeside + 8) | (blueBeside + 8), 4);

    const auto whole = static_cast<std::uint32_t>(WholeColor) | static_cast<std::uint32_t>(redOf(color)) << 8 |
                       static_cast<std::uint32_t>(greenOf(color)) << 16 | static_cast<std::uint32_t>(blueOf(color)) << 24;
    const std::array codes{Code{whole, 4},
                           Code{static_cast<std::uint32_t>(LargerStepKind | (green + 32) | (blueBeside + 8) << 8 | (redBeside + 8) << 12), 2},
                           Code{static_cast<std::uint32_t>(SmallStepKind | (red + 2) << 4 | (green + 2) << 2 | (blue + 2)), 1},
                           Code{static_cast<std::uint32_t>(SeenKind) | static_cast<std::uint32_t>(place), 1}};
    // By whether it was seen, is a small step, and is a larger one
    constexpr std::array<std::uint8_t, 8> Best = {0, 1, 2, 2, 3, 3, 3, 3};
    return codes[Best[static_cast<std::size_t>(isSeen) << 2 | static_cast<std::size_t>(isSmall) << 1 | static_cast<std::size_t>(isLarger)]];
}

}  // namespace

void packPixels(std::span<const std::byte> pixels, std::vector<std::byte>& out) {
    // Each code is written as four bytes, and the next one begins where it really ends.
    out.resize(pixels.size() / Image::BytesPerPixel * MostBytesPerPixel + sizeof(std::uint32_t));
    std::byte* end = out.data();
    const auto putRun = [&end](int length) { *end++ = static_cast<std::byte>(RunKind | (length - 1)); };
    SeenColors seen{};
    Rgb previous = 0;
    int run = 0;
    for (std::size_t at = 0; at < pixels.size(); at += Image::BytesPerPixel) {
        const Rgb color = loadColor(&pixels[at]);
        if (color == previous) {
            if (++run == LongestRun) {
                putRun(std::exchange(run, 0));
            }
            continue;
        }
        if (run > 0) {
            putRun(std::exchange(run, 0));
        }
        const std::size_t place = seenPlace(color);
        const bool isSeen = std::exchange(seen[place], color) == color;
        const Code code = codeFor(previous, color, place, isSeen);
        std::memcpy(end, &code.bytes, sizeof code.bytes);
        end += code.length;
        previous = color;
    }
    if (run > 0) {
        putRun(run);
    }
    out.resize(static_cast<std::size_t>(end - out.data()));
}

std::optional<std::size_t> packedSize(std::span<const std::byte> packed, std::size_t pixels) noexcept {
    std::size_t at = 0;
    while (pixels > 0) {
        if (at >= packed.size()) {
            return std::nullopt;
        }
        const int code = std::to_integer<int>(packed[at]);
        std::size_t covers = 1;
        if (code == WholeColor) {
            at += 4;
        } else if ((code & Kind) == LargerStepKind) {
            at += 2;
        } else {
            covers += (code & Kind) == RunKind ? static_cast<std::size_t>(code & Payload) : 0;
            ++at;
        }
        pixels -= std::min(pixels, covers);
    }
    return at <= packed.size() ? std::optional(at) : std::nullopt;
}

void unpackPixels(const std::byte* packed, std::span<std::byte> pixels) {
    SeenColors seen{};
    Rgb previous = 0;
    int run = 0;
    const auto take = [&packed] { return std::to_integer<int>(*packed++); };
    for (std::size_t at = 0; at < pixels.size(); at += Image::BytesPerPixel) {
        if (run > 0) {
            --run;
        } else {
            const int code = take();
            const int payload = code & Payload;
            int red = redOf(previous);
            int green = greenOf(previous);
            int blue = blueOf(previous);
            if (code == WholeColor) {
                red = take();
                green = take();
                blue = take();
            } else if ((code & Kind) == RunKind) {
                run = payload;
            } else if ((code & Kind) == SmallStepKind) {
                red += (payload >> 4) - 2;
                green += ((payload >> 2) & 3) - 2;
                blue += (payload & 3) - 2;
            } else if ((code & Kind) == LargerStepKind) {
                const int others = take();
                const int step = payload - 32;
                red += step + (others >> 4) - 8;
                green += step;
                blue += step + (others & 0xF) - 8;
            } else {
                const Rgb color = seen[static_cast<std::size_t>(payload)];
                red = redOf(color);
                green = greenOf(color);
                blue = blueOf(color);
            }
            previous = makeRgb(red & 0xFF, green & 0xFF, blue & 0xFF);
            seen[seenPlace(previous)] = previous;
        }
        storeColor(&pixels[at], previous);
    }
}

}  // namespace snip::recorder
