#pragma once

#include "core/Image.h"
#include "recorder/Area.h"
#include "recorder/Mask.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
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

    // Throws if there is no room left.
    virtual std::span<std::byte> newBlock(std::size_t size) = 0;
};

class HeapBlocks final : public BlockSource {
public:
    std::span<std::byte> newBlock(std::size_t size) override;

private:
    std::vector<std::unique_ptr<std::byte[]>> blocks_;
};

// A picture in a PictureStore, as its tiles in reading order. Cheap to copy, and valid as long
// as the store.
struct StoredPicture {
    std::vector<const std::byte*> tiles;

    friend bool operator==(const StoredPicture&, const StoredPicture&) = default;
};

// Keeps the pictures of a recording in as little room as is quick to make. Pictures are cut
// into tiles, and equal tiles are kept once, so what stands still costs nothing.
//
// One thread adds pictures. Any thread can read those it was given.
class PictureStore {
public:
    PictureStore(std::uint32_t width, std::uint32_t height, std::unique_ptr<BlockSource> blocks);

    // Throws std::invalid_argument for a picture of another size, and whatever the block
    // source throws. The store can still be read after that.
    [[nodiscard]] StoredPicture add(const Image& image);

    // `picture`, but with what `source` has where the mask is painted. Takes little time for
    // a small mask, however large the pictures are.
    [[nodiscard]] StoredPicture combine(const StoredPicture& picture, const StoredPicture& source,
                                        const Mask& mask);

    // Copies a part of a picture into an image of that size.
    void read(const StoredPicture& picture, const Area& part, Image& image) const;
    // The same, for an image that already holds that part of `before`. That can be null.
    void readChanges(const StoredPicture* before, const StoredPicture& picture, const Area& part,
                     Image& image) const;

    [[nodiscard]] std::uint32_t width() const noexcept { return latest_.width(); }
    [[nodiscard]] std::uint32_t height() const noexcept { return latest_.height(); }
    [[nodiscard]] std::uint64_t bytesUsed() const noexcept { return bytesUsed_; }

private:
    static constexpr std::uint32_t TileSide = 64;

    using TilePixels = std::array<std::byte, std::size_t{TileSide} * TileSide * Image::BytesPerPixel>;

    [[nodiscard]] std::uint32_t across() const noexcept;
    [[nodiscard]] std::uint32_t down() const noexcept;
    [[nodiscard]] Area areaOf(std::size_t tile) const noexcept;
    bool takeChanges(const Area& tile, const Image& image);
    void readTile(const std::byte* packed, const Area& tile, TilePixels& pixels) const;
    template <typename RowOf>
    [[nodiscard]] const std::byte* storeTile(const Area& tile, RowOf&& rowOf);
    [[nodiscard]] std::byte* room(std::size_t size);

    std::unique_ptr<BlockSource> blocks_;
    std::span<std::byte> free_;
    std::uint64_t bytesUsed_ = 0;

    Image latest_;
    StoredPicture latestTiles_;
    std::vector<std::byte> packed_;
    // Tiles by a hash of their packed bytes. The size keeps apart what the hash doesn't.
    struct Known {
        const std::byte* tile;
        std::size_t size;
    };
    std::unordered_multimap<std::uint64_t, Known> known_;
};

}  // namespace snip::recorder
