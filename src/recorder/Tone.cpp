#include "recorder/Tone.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace snip::recorder {
namespace {

constexpr int AsItWas = 256;

int saturationFor(const ColorChoice& choice) {
    if (choice.mode == ColorMode::Grayscale || choice.mode == ColorMode::Monochrome) {
        return 0;
    }
    // Up to three times as much, because twice is hardly seen on most screens.
    const int change = choice.saturation * AsItWas / ColorChoice::MostTone;
    return AsItWas + (change > 0 ? 2 * change : change);
}

// How bright a color looks, from 0 to 255 times 256.
constexpr int brightnessOf(Rgb color) noexcept {
    return redOf(color) * 77 + greenOf(color) * 150 + blueOf(color) * 29;
}

}  // namespace

Tone::Tone(const ColorChoice& choice) : saturation_(saturationFor(choice)) {
    // As steep as an angle says, so that both ends of the slider reach as far.
    const double steepness = std::tan((choice.contrast * 0.9 / ColorChoice::MostTone + 1) * std::numbers::pi / 4);
    const double shift = choice.brightness * 1.28;
    for (std::size_t i = 0; i < levels_.size(); ++i) {
        const double level = (static_cast<double>(i) - 127.5) * steepness + 127.5 + shift;
        levels_[i] = static_cast<std::uint8_t>(std::clamp(std::lround(level), 0L, 255L));
    }
    isNeutral_ = choice.brightness == 0 && choice.contrast == 0 && saturation_ == AsItWas;
}

Rgb Tone::of(Rgb color) const noexcept {
    const auto level = [this](int channel) { return int{levels_[static_cast<std::size_t>(channel)]}; };
    const Rgb leveled = makeRgb(level(redOf(color)), level(greenOf(color)), level(blueOf(color)));
    if (saturation_ == AsItWas) {
        return leveled;
    }
    const int gray = brightnessOf(leveled);
    const auto mixed = [&](int channel) {
        const int mix = (gray * (AsItWas - saturation_) + channel * AsItWas * saturation_ + (1 << 15)) >> 16;
        return std::clamp(mix, 0, 255);
    };
    return makeRgb(mixed(redOf(leveled)), mixed(greenOf(leveled)), mixed(blueOf(leveled)));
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
