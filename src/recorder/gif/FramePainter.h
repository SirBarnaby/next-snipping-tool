#pragma once

#include "recorder/Area.h"
#include "recorder/Color.h"
#include "recorder/gif/ColorTable.h"
#include "recorder/gif/LzwPacker.h"
#include "recorder/gif/NearestColors.h"
#include "recorder/gif/Palette.h"
#include "recorder/gif/Picture.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace snip::recorder::gif {

// Chooses what to write for one frame, row by row from the top of the changed area.
//
// Every choice is made against what is shown, not against the picture before, so that small
// differences never add up over time.
class FramePainter {
public:
    struct Pictures {
        const Picture& before;
        const Picture& wanted;
        Picture& shown;  // what a viewer sees: before a row is painted, and after
    };

    // Keeps using what it is given. `nearest` belongs to the table, and is null if that holds
    // every color that is new. Otherwise smooth parts are dithered and busy parts get leeway for
    // the packer.
    FramePainter(Pictures pictures, const Area& area, const ColorTable& table,
                 NearestColors* nearest, const Closeness& closeness = {});

    void paintRow(std::uint32_t y);

    [[nodiscard]] const PixelChoices& choices() const noexcept { return choices_; }

private:
    struct Choice {
        std::uint8_t first = Unchanged;
        std::uint8_t second = Unchanged;
        std::uint16_t leeway = 0;
    };
    // How much a pixel differs from its neighbors, along the row and along the column.
    struct Detail {
        int across = 0;
        int down = 0;
    };
    // What each channel was off by, passed on to the pixels around it.
    using Error = std::array<int, 3>;

    [[nodiscard]] Choice keep(Rgb shown) const;
    [[nodiscard]] Choice paintExactly(Rgb wanted, Rgb& shown) const;
    [[nodiscard]] Choice paintClosely(Rgb wanted, Rgb& shown, std::uint32_t x, std::uint32_t y);
    [[nodiscard]] Detail detailAt(std::uint32_t x, std::uint32_t y) const;
    [[nodiscard]] bool isCloseEnough(Rgb wanted, Rgb shown) const noexcept;
    [[nodiscard]] Rgb dithered(Rgb color, std::uint32_t x, std::uint32_t y) const;
    [[nodiscard]] Rgb withPattern(Rgb color, std::uint32_t x, std::uint32_t y) const;
    [[nodiscard]] Rgb withError(Rgb color, std::uint32_t x) const;
    void passOnError(Rgb target, Rgb result, std::uint32_t x);

    Pictures pictures_;
    Area area_;
    const ColorTable& table_;
    NearestColors* nearest_;
    Closeness closeness_;
    int patternReach_ = 0;  // how far the pattern moves a color, up or down, times 128
    PixelChoices choices_;

    // For this row and the next, with a spare entry at both ends.
    std::vector<Error> errors_;
    std::vector<Error> nextErrors_;
};

}  // namespace snip::recorder::gif
