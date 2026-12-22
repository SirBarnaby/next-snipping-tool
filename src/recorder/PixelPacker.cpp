#include "recorder/PixelPacker.h"

#include <cstring>

namespace snip::recorder {
namespace {

constexpr std::size_t BytesPerPixel = 4;
constexpr std::uint32_t ColorBits = 0x00FFFFFF;
constexpr std::uint32_t OpaqueAlpha = 0xFF000000;

// The upper two bits say what the lower six mean.
constexpr unsigned Kind = 0xC0;
constexpr unsigned Payload = 0x3F;
constexpr unsigned SeenKind = 0x00;
constexpr unsigned SmallStepKind = 0x40;
constexpr unsigned LargerStepKind = 0x80;
constexpr unsigned RunKind = 0xC0;
constexpr unsigned WholeColor = 0xFE;  // takes the place of a run of 63
constexpr std::uint32_t LongestRun = 62;

constexpr unsigned redOf(std::uint32_t color) { return (color >> 16) & 0xFF; }
constexpr unsigned greenOf(std::uint32_t color) { return (color >> 8) & 0xFF; }
constexpr unsigned blueOf(std::uint32_t color) { return color & 0xFF; }

constexpr std::size_t seenPlace(std::uint32_t color) {
    return (redOf(color) * 3 + greenOf(color) * 5 + blueOf(color) * 7) % 64;
}

// Steps wrap around, so 255 to 0 is one step up.
constexpr int stepBetween(unsigned from, unsigned to) {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(to - from));
}
constexpr bool fits(int step, int limit) { return step >= -limit && step < limit; }

void put(std::vector<std::byte>& out, unsigned value) { out.push_back(static_cast<std::byte>(value)); }

void putColor(std::vector<std::byte>& out, std::uint32_t previous, std::uint32_t color) {
    const int red = stepBetween(redOf(previous), redOf(color));
    const int green = stepBetween(greenOf(previous), greenOf(color));
    const int blue = stepBetween(blueOf(previous), blueOf(color));
    if (fits(red, 2) && fits(green, 2) && fits(blue, 2)) {
        put(out, SmallStepKind | static_cast<unsigned>((red + 2) << 4 | (green + 2) << 2 | (blue + 2)));
    } else if (fits(green, 32) && fits(red - green, 8) && fits(blue - green, 8)) {
        put(out, LargerStepKind | static_cast<unsigned>(green + 32));
        put(out, static_cast<unsigned>((red - green + 8) << 4 | (blue - green + 8)));
    } else {
        put(out, WholeColor);
        put(out, redOf(color));
        put(out, greenOf(color));
        put(out, blueOf(color));
    }
}

}  // namespace

void PixelPacker::pack(std::span<const std::byte> pixels, std::vector<std::byte>& out) {
    for (std::size_t at = 0; at < pixels.size(); at += BytesPerPixel) {
        std::uint32_t color = 0;
        std::memcpy(&color, &pixels[at], BytesPerPixel);
        color &= ColorBits;
        if (color == previous_) {
            if (++run_ == LongestRun) {
                finish(out);
            }
            continue;
        }
        finish(out);
        const std::size_t place = seenPlace(color);
        if (seen_[place] == color) {
            put(out, SeenKind | static_cast<unsigned>(place));
        } else {
            seen_[place] = color;
            putColor(out, previous_, color);
        }
        previous_ = color;
    }
}

void PixelPacker::finish(std::vector<std::byte>& out) {
    if (run_ > 0) {
        put(out, RunKind | (run_ - 1));
        run_ = 0;
    }
}

void PixelUnpacker::unpack(std::span<std::byte> pixels) {
    const auto take = [this] { return std::to_integer<unsigned>(*next_++); };
    for (std::size_t at = 0; at < pixels.size(); at += BytesPerPixel) {
        if (run_ > 0) {
            --run_;
        } else {
            const unsigned code = take();
            const unsigned payload = code & Payload;
            unsigned red = redOf(previous_);
            unsigned green = greenOf(previous_);
            unsigned blue = blueOf(previous_);
            if (code == WholeColor) {
                red = take();
                green = take();
                blue = take();
            } else if ((code & Kind) == RunKind) {
                run_ = payload;
            } else if ((code & Kind) == SmallStepKind) {
                red += (payload >> 4) - 2;
                green += ((payload >> 2) & 3) - 2;
                blue += (payload & 3) - 2;
            } else if ((code & Kind) == LargerStepKind) {
                const unsigned others = take();
                const unsigned step = payload - 32;
                red += step + (others >> 4) - 8;
                green += step;
                blue += step + (others & 0xF) - 8;
            } else {
                red = redOf(seen_[payload]);
                green = greenOf(seen_[payload]);
                blue = blueOf(seen_[payload]);
            }
            previous_ = (red & 0xFF) << 16 | (green & 0xFF) << 8 | (blue & 0xFF);
            seen_[seenPlace(previous_)] = previous_;
        }
        const std::uint32_t pixel = previous_ | OpaqueAlpha;
        std::memcpy(&pixels[at], &pixel, BytesPerPixel);
    }
}

}  // namespace snip::recorder
