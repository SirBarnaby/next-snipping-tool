#pragma once

#include <cstdint>

namespace snip::recorder {

// Where the colors of a GIF come from.
enum class ColorMode : std::uint8_t {
    EachFrame,   // the closest ones, and a frame gets a table of its own where that is worth it
    AllFrames,   // one table for the whole GIF, made from all of its frames
    Fixed,       // the same 256 in every GIF
    Grayscale,
    Monochrome,  // black and white
};
inline constexpr std::uint8_t ColorModes = 5;

// How colors are shown that the table doesn't have.
enum class Dithering : std::uint8_t {
    None,       // as the closest one, which leaves bands
    Pattern,    // mixed in a pattern that stays in its place, so it packs well
    Diffusion,  // mixed without a pattern, which looks best
};
inline constexpr std::uint8_t Ditherings = 3;

// What the person wants the colors of a GIF to be like.
struct ColorChoice {
    static constexpr std::uint32_t FewestColors = 2;
    static constexpr std::uint32_t MostColors = 256;
    static constexpr std::uint32_t MostIgnored = 32;
    static constexpr std::int32_t MostTone = 100;
    static constexpr std::int32_t MostHue = 180;

    ColorMode mode = ColorMode::EachFrame;
    std::uint32_t most = MostColors;  // in one table. Fixed and Monochrome have their own number
    Dithering dithering = Dithering::Diffusion;
    std::uint32_t amount = 75;  // of dithering, in percent
    // Something that changes by fewer steps than this in each channel stays as it is.
    std::uint32_t ignored = 0;
    // From -100 to 100, and 0 is as it was recorded.
    std::int32_t brightness = 0;
    std::int32_t contrast = 0;
    std::int32_t saturation = 0;
    std::int32_t hue = 0;  // how far all colors are turned, in degrees of the color wheel

    [[nodiscard]] bool isGray() const noexcept { return mode == ColorMode::Grayscale || mode == ColorMode::Monochrome; }
    // The person can't say how many there are.
    [[nodiscard]] bool hasOwnNumber() const noexcept { return mode == ColorMode::Fixed || mode == ColorMode::Monochrome; }
    [[nodiscard]] std::uint32_t mostInTable() const noexcept {
        return mode == ColorMode::Monochrome ? 2 : mode == ColorMode::Fixed ? MostColors : most;
    }
    // So close to what was recorded that nobody sees a difference.
    [[nodiscard]] bool keepsColors() const noexcept { return mode == ColorMode::EachFrame && most == MostColors; }
    // Only what makes a picture look different before its colors are reduced, see Tone.
    [[nodiscard]] ColorChoice toneOnly() const noexcept {
        return {.mode = isGray() ? ColorMode::Grayscale : ColorMode::EachFrame,
                .brightness = brightness,
                .contrast = contrast,
                .saturation = isGray() ? 0 : saturation,
                .hue = isGray() ? 0 : hue};
    }

    [[nodiscard]] bool isPossible() const noexcept {
        const auto isTone = [](std::int32_t tone) { return tone >= -MostTone && tone <= MostTone; };
        return static_cast<std::uint8_t>(mode) < ColorModes && static_cast<std::uint8_t>(dithering) < Ditherings &&
               most >= FewestColors && most <= MostColors && amount <= 100 && ignored <= MostIgnored &&
               isTone(brightness) && isTone(contrast) && isTone(saturation) && hue >= -MostHue && hue <= MostHue;
    }

    friend bool operator==(const ColorChoice&, const ColorChoice&) = default;
};

}  // namespace snip::recorder
