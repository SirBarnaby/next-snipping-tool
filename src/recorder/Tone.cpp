#include "recorder/Tone.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace snip::recorder {
namespace {

// How bright red, green and blue look, out of 1.
constexpr std::array<double, 3> Bright = {77.0 / 256, 150.0 / 256, 29.0 / 256};

double saturationFor(const ColorChoice& choice) {
    if (choice.isGray()) {
        return 0;
    }
    // Up to three times as much, because twice is hardly seen on most screens.
    const double change = static_cast<double>(choice.saturation) / ColorChoice::MostTone;
    return 1 + (change > 0 ? 2 * change : change);
}

}  // namespace

// Turned around gray, which stays as it is, like every color as bright as it was.
Tone::Mix Tone::mixFor(const ColorChoice& choice) {
    const auto [red, green, blue] = Bright;
    const double angle = choice.hue * std::numbers::pi / 180;
    const double along = std::cos(angle) * saturationFor(choice);
    const double aside = std::sin(angle) * saturationFor(choice);
    // Where a quarter of a turn takes each color
    const double turn[3][3] = {{-red, -green, 1 - blue},
                               {(red * red + blue * (1 - red)) / green, red - blue, -(red * (1 - blue) + blue * blue) / green},
                               {red - 1, green, blue}};
    Mix mix{};
    for (std::size_t to = 0; to < mix.size(); ++to) {
        int others = 0;
        for (std::size_t from = 0; from < mix.size(); ++from) {
            if (from != to) {
                mix[to][from] = static_cast<int>(std::lround(Whole * (Bright[from] * (1 - along) + turn[to][from] * aside)));
                others += mix[to][from];
            }
        }
        mix[to][to] = Whole - others;  // or gray would get a color from rounding
    }
    return mix;
}

Tone::Tone(const ColorChoice& choice) : mix_(mixFor(choice)), isMixed_(choice.isGray() || choice.saturation != 0 || choice.hue != 0) {
    // As steep as an angle says, so that both ends of the slider reach as far.
    const double steepness = std::tan((choice.contrast * 0.9 / ColorChoice::MostTone + 1) * std::numbers::pi / 4);
    const double shift = choice.brightness * 1.28;
    for (std::size_t i = 0; i < levels_.size(); ++i) {
        const double level = (static_cast<double>(i) - 127.5) * steepness + 127.5 + shift;
        levels_[i] = static_cast<std::uint8_t>(std::clamp(std::lround(level), 0L, 255L));
    }
    isNeutral_ = choice.brightness == 0 && choice.contrast == 0 && !isMixed_;
}

Rgb Tone::of(Rgb color) const noexcept {
    const auto level = [this](int channel) { return int{levels_[static_cast<std::size_t>(channel)]}; };
    const Rgb leveled = makeRgb(level(redOf(color)), level(greenOf(color)), level(blueOf(color)));
    if (!isMixed_) {
        return leveled;
    }
    const auto mixed = [&](const std::array<int, 3>& of) {
        return std::clamp((redOf(leveled) * of[0] + greenOf(leveled) * of[1] + blueOf(leveled) * of[2] + Whole / 2) >> 16, 0, 255);
    };
    return makeRgb(mixed(mix_[0]), mixed(mix_[1]), mixed(mix_[2]));
}

void Tone::apply(const Image& from, Image& to, const Area& area) const {
    for (std::uint32_t y = area.top; y < area.bottom; ++y) {
        const std::size_t start = std::size_t{area.left} * Image::BytesPerPixel;
        const std::byte* source = from.row(y).data() + start;
        std::byte* target = to.row(y).data() + start;
        // Most pixels are like the one before them.
        Rgb last = loadColor(source);
        Rgb toned = of(last);
        for (std::uint32_t x = area.left; x < area.right; ++x) {
            if (const Rgb color = loadColor(source); color != last) {
                last = color;
                toned = of(color);
            }
            storeColor(target, toned);
            source += Image::BytesPerPixel;
            target += Image::BytesPerPixel;
        }
    }
}

}  // namespace snip::recorder
