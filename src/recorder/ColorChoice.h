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

    [[nodiscard]] bool isPossible() const noexcept {
        const auto isTone = [](std::int32_t tone) { return tone >= -MostTone && tone <= MostTone; };
        return static_cast<std::uint8_t>(mode) < ColorModes && static_cast<std::uint8_t>(dithering) < Ditherings &&
               most >= FewestColors && most <= MostColors && amount <= 100 && ignored <= MostIgnored &&
               isTone(brightness) && isTone(contrast) && isTone(saturation);
    }

    friend bool operator==(const ColorChoice&, const ColorChoice&) = default;
};

}  // namespace snip::recorder
