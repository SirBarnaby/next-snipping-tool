#include "recorder/PixelPacker.h"

#include "core/Image.h"
#include "recorder/Color.h"

#include <algorithm>
#include <array>
#include <cstdint>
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
constexpr bool fits(int step, int limit) { return step >= -limit && step < limit; }

void put(std::vector<std::byte>& out, int value) { out.push_back(static_cast<std::byte>(value)); }

void putRun(std::vector<std::byte>& out, int length) {
    if (length > 0) {
        put(out, RunKind | (length - 1));
    }
}

void putColor(std::vector<std::byte>& out, Rgb previous, Rgb color) {
    const int red = stepBetween(redOf(previous), redOf(color));
    const int green = stepBetween(greenOf(previous), greenOf(color));
    const int blue = stepBetween(blueOf(previous), blueOf(color));
    if (fits(red, 2) && fits(green, 2) && fits(blue, 2)) {
        put(out, SmallStepKind | (red + 2) << 4 | (green + 2) << 2 | (blue + 2));
    } else if (fits(green, 32) && fits(red - green, 8) && fits(blue - green, 8)) {
        put(out, LargerStepKind | (green + 32));
        put(out, (red - green + 8) << 4 | (blue - green + 8));
    } else {
        put(out, WholeColor);
        put(out, redOf(color));
        put(out, greenOf(color));
        put(out, blueOf(color));
    }
}

}  // namespace

void packPixels(std::span<const std::byte> pixels, std::vector<std::byte>& out) {
    SeenColors seen{};
    Rgb previous = 0;
    int run = 0;
    out.clear();
    for (std::size_t at = 0; at < pixels.size(); at += Image::BytesPerPixel) {
        const Rgb color = loadColor(&pixels[at]);
        if (color == previous) {
            if (++run == LongestRun) {
                putRun(out, std::exchange(run, 0));
            }
            continue;
        }
        putRun(out, std::exchange(run, 0));
        const std::size_t place = seenPlace(color);
        if (seen[place] == color) {
            put(out, SeenKind | static_cast<int>(place));
        } else {
            seen[place] = color;
            putColor(out, previous, color);
        }
        previous = color;
    }
    putRun(out, run);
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
