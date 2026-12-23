#pragma once

#include "core/Image.h"
#include "recorder/Area.h"
#include "recorder/Mask.h"
#include "recorder/TileLists.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace snip::recorder {

// Hands out large pieces of memory, and keeps them until it is destroyed.
class BlockSource {
public:
    BlockSource() = default;
    BlockSource(const BlockSource&) = delete;
    BlockSource& operator=(const BlockSource&) = delete;
    BlockSource(BlockSource&&) = delete;
    BlockSource& operator=(BlockSource&&) = delete;
    virtual ~BlockSource() = default;

    // Far more than one tile needs.
    static constexpr std::size_t BlockSize = std::size_t{16} << 20;

    // The next BlockSize bytes. Throws if there is no room left.
    virtual std::span<std::byte> newBlock() = 0;
};

class HeapBlocks final : public BlockSource {
public:
    std::span<std::byte> newBlock() override;

private:
    std::vector<std::unique_ptr<std::byte[]>> blocks_;
};

// Keeps the pictures of a recording in as little room as is quick to make. Pictures are cut
// into tiles, and equal tiles are kept once, so what stands still costs nothing.
//
// One thread adds pictures. Any thread can read those it was given.
class PictureStore {
public:
    PictureStore(std::uint32_t width, std::uint32_t height,
                 std::unique_ptr<BlockSource> blocks = std::make_unique<HeapBlocks>());

    // Throws std::invalid_argument for a picture of another size, and whatever the block
    // source throws. The store can still be read after that.
    [[nodiscard]] StoredPicture add(const Image& image);

    // A picture of tiles that were packed before, all of them, as when a recording is handed over.
    [[nodiscard]] StoredPicture list(std::span<const Tile> tiles);
    // Copies a packed tile from somewhere else, unless there is an equal one.
    [[nodiscard]] Tile storeTile(std::span<const std::byte> bytes);

    // Each of these pictures, but with what `source` has where the mask is painted. Tiles that
    // several of them share are worked out once, and all cores help with the rest.
    [[nodiscard]] std::vector<StoredPicture> combine(std::span<const StoredPicture* const> pictures,
                                                     const StoredPicture& source, const Mask& mask);

    // Copies a part of a picture into an image of that size. If the image already holds that
    // part of `before`, except for the area `stale`, only what is different is read. Returns
    // the area of the picture that holds everything it wrote.
    Area read(const StoredPicture& picture, const Area& part, Image& image,
              const StoredPicture* before = nullptr, const Area& stale = {}) const;

    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] Area area() const noexcept { return {.right = width_, .bottom = height_}; }
    [[nodiscard]] std::uint64_t bytesUsed() const noexcept { return bytesUsed_; }
    [[nodiscard]] const BlockSource& blocks() const noexcept { return *blocks_; }

    // How a picture is cut into tiles.
    [[nodiscard]] static std::size_t tilesIn(std::uint32_t width, std::uint32_t height) noexcept;
    [[nodiscard]] std::size_t pixelsInTile(std::size_t tile) const noexcept;

private:
    static constexpr std::uint32_t TileSide = 64;

    using TilePixels = std::array<std::byte, std::size_t{TileSide} * TileSide * Image::BytesPerPixel>;

    [[nodiscard]] std::uint32_t across() const noexcept;
    [[nodiscard]] std::uint32_t down() const noexcept;
    [[nodiscard]] Area areaOf(std::size_t tile) const noexcept;
    static std::span<std::byte> pixelsOf(TilePixels& pixels, const Area& tile);

    // What something in the old pictures becomes in the new ones.
    using NewParts = std::unordered_map<const TileLists::Part*, const TileLists::Part*>;
    using NewTiles = std::unordered_map<Tile, Tile>;
    void combinePart(NewParts& parts, std::size_t number, const TileLists::Part& source, const Mask& mask);
    void combineTile(NewTiles& tiles, std::size_t place, Tile source, const Mask& mask);

    std::uint32_t width_;
    std::uint32_t height_;
    std::unique_ptr<BlockSource> blocks_;
    std::span<std::byte> free_;
    std::uint64_t bytesUsed_ = 0;

    std::vector<TilePixels> latest_;  // rows without gaps, also in the smaller tiles at the edges.
                                      // Empty until a picture is added
    std::vector<Tile> latestTiles_;
    TileLists lists_;
    std::vector<std::byte> packed_;
    // Packed tiles by their hash, which a set would work out again whenever it grows.
    std::unordered_multimap<std::uint64_t, std::string_view> known_;
};

}  // namespace snip::recorder
