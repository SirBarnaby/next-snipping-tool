#include "recorder/gif/Palette.h"

#include "recorder/Color.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace snip::recorder::gif {
namespace {

// With fewer colors than this, busy places need dithering as well.
constexpr std::size_t EnoughColors = 64;

// One value of a table means that nothing changes. From here on that one is left out of the number, or
// 128 colors would need a table for 256.
constexpr std::uint32_t FewColors = 8;

std::size_t tableSizeFor(std::uint32_t most) {
    return std::min<std::size_t>(most >= FewColors ? most - 1 : most, ColorTable::MostColors);
}

// Six steps of each channel in every mixture, and the rest are grays, which screens are full of.
ColorTable fixedTable() {
    constexpr int Steps = 6;
    constexpr int StepSize = 255 / (Steps - 1);
    std::vector<Rgb> colors;
    for (int red = 0; red < Steps; ++red) {
        for (int green = 0; green < Steps; ++green) {
            for (int blue = 0; blue < Steps; ++blue) {
                colors.push_back(makeRgb(red * StepSize, green * StepSize, blue * StepSize));
            }
        }
    }
    constexpr int Grays = 40;
    for (int i = 1; i < Grays; ++i) {
        if (const int gray = i * 255 / Grays; gray % StepSize != 0) {  // or it is one of those above
            colors.push_back(makeRgb(gray, gray, gray));
        }
    }
    return ColorTable::ofThese(std::move(colors));
}

// From black to white in even steps.
ColorTable grays(std::size_t most) {
    std::vector<Rgb> colors;
    const auto last = static_cast<int>(most) - 1;
    for (int i = 0; i <= last; ++i) {
        const int gray = (i * 255 + last / 2) / last;
        colors.push_back(makeRgb(gray, gray, gray));
    }
    return ColorTable::ofThese(std::move(colors));
}

std::optional<ColorTable> onlyTable(const ColorChoice& choice, const ColorCounter* all, std::size_t most) {
    switch (choice.mode) {
        case ColorMode::AllFrames:
            return all ? std::optional(ColorTable::forColors(*all, most, Care::Thorough)) : std::nullopt;
        case ColorMode::Fixed:
            return fixedTable();
        case ColorMode::Monochrome:
            return ColorTable::ofThese({makeRgb(0, 0, 0), makeRgb(255, 255, 255)});
        case ColorMode::Grayscale:
            return grays(most);
        case ColorMode::EachFrame:
            break;
    }
    return std::nullopt;
}

}  // namespace

Palette paletteFor(const ColorChoice& choice, const ColorCounter* all) {
    const std::size_t most = tableSizeFor(choice.most);
    Palette palette{.most = most, .fixed = onlyTable(choice, all, most)};
    if (palette.fixed) {
        palette.most = palette.fixed->colors().size();
    }
    palette.closeness = {.dithering = choice.dithering,
                         .amount = static_cast<int>(choice.amount),
                         .isForAll = palette.most < EnoughColors,
                         .ignored = stepsApart(choice.ignored)};
    return palette;
}

}  // namespace snip::recorder::gif
