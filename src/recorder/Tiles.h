#pragma once

#include "core/Image.h"
#include "recorder/Area.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace snip::recorder {

// How a picture is cut into tiles, in reading order. Those at the right and bottom can be smaller.
struct TileGrid {
    static constexpr std::uint32_t Side = 64;
    static constexpr std::size_t MostBytes = std::size_t{Side} * Side * Image::BytesPerPixel;

    std::uint32_t width = 0;  // of the picture
    std::uint32_t height = 0;

    [[nodiscard]] constexpr std::uint32_t across() const noexcept { return (width + Side - 1) / Side; }
    [[nodiscard]] constexpr std::uint32_t down() const noexcept { return (height + Side - 1) / Side; }
    [[nodiscard]] constexpr std::size_t count() const noexcept { return std::size_t{across()} * down(); }
    [[nodiscard]] constexpr Area areaOf(std::size_t tile) const noexcept {
        assert(tile < count());
        const auto left = static_cast<std::uint32_t>(tile % across()) * Side;
        const auto top = static_cast<std::uint32_t>(tile / across()) * Side;
        return {.left = left,
                .top = top,
                .right = std::min(left + Side, width),
                .bottom = std::min(top + Side, height)};
    }
    [[nodiscard]] constexpr std::size_t pixelsIn(std::size_t tile) const noexcept {
        const Area area = areaOf(tile);
        return std::size_t{area.width()} * area.height();
    }

    friend bool operator==(const TileGrid&, const TileGrid&) = default;
};

// Some tiles of a picture.
class TileSet {
public:
    TileSet() = default;
    explicit TileSet(const TileGrid& grid) : grid_(grid), has_(grid.count()) {}  // none of them
    [[nodiscard]] static TileSet all(const TileGrid& grid);

    // Every tile that the area touches. What lies outside the picture doesn't count.
    void add(const Area& area);
    // Of the same picture, or an empty set.
    void add(const TileSet& others);

    [[nodiscard]] const TileGrid& grid() const noexcept { return grid_; }
    [[nodiscard]] bool has(std::size_t tile) const { return has_[tile]; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0; }
    [[nodiscard]] std::size_t count() const noexcept { return count_; }
    // The same as pixels, in as few areas as are quickly found. None of them lies over another.
    [[nodiscard]] std::vector<Area> areas() const;

private:
    void add(std::size_t tile);

    TileGrid grid_;
    std::vector<bool> has_;
    std::size_t count_ = 0;
};

// Some tiles of a picture with their pixels: what may be different from the picture before. A
// screen is large and mostly stands still, so this is all that is read and compared of it.
class Patch {
public:
    // Makes room for these tiles. Their pixels are to be filled in after that. Memory that this had
    // is used again, because getting so much anew takes time.
    void begin(TileSet tiles);

    // From rows of BGRA pixels, of which the first one is the upper left of the area. Only what is
    // in these tiles is taken. The alpha means nothing on a screen and becomes opaque.
    void fill(const Area& area, const std::byte* rows, std::size_t stride);
    void fill(const Image& whole);

    // What an older patch has and this one doesn't. After that this one is everything that is new
    // since the picture before the older one.
    void addOlder(const Patch& older);

    [[nodiscard]] const TileSet& tiles() const noexcept { return tiles_; }
    // Rows without gaps. Only for a tile that it has.
    [[nodiscard]] std::span<const std::byte> pixelsOf(std::size_t tile) const;

    // All of the picture, if it has every tile.
    [[nodiscard]] Image toImage() const;

private:
    [[nodiscard]] std::span<std::byte> roomFor(std::size_t tile);

    TileSet tiles_;
    std::vector<std::size_t> places_;  // of each tile among those that are here
    std::vector<std::byte> pixels_;    // as much for each of them
};

}  // namespace snip::recorder
