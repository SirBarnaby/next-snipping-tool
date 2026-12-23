#include "recorder/PictureStore.h"

#include "recorder/PixelPacker.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace snip::recorder {
namespace {

// One row of `part`, in pixels that hold all of `whole`.
template <typename Byte>
std::span<Byte> rowOf(std::span<Byte> pixels, const Area& whole, const Area& part, std::uint32_t y) {
    const std::size_t start = std::size_t{y - whole.top} * whole.width() + (part.left - whole.left);
    return pixels.subspan(start * Image::BytesPerPixel,
                          std::size_t{part.width()} * Image::BytesPerPixel);
}

// Reads 8 bytes at a time, unlike std::hash in Microsoft's library.
std::uint64_t hashOf(std::span<const std::byte> bytes) {
    constexpr std::uint64_t Multiplier = 0x9E3779B97F4A7C15;
    std::uint64_t hash = bytes.size();
    while (!bytes.empty()) {
        std::uint64_t value = 0;
        const std::size_t size = std::min(bytes.size(), sizeof value);
        std::memcpy(&value, bytes.data(), size);
        hash = (hash ^ value) * Multiplier;
        hash ^= hash >> 32;
        bytes = bytes.subspan(size);
    }
    return hash;
}

std::string_view asText(std::span<const std::byte> bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

}  // namespace

std::span<std::byte> HeapBlocks::newBlock() {
    blocks_.push_back(std::make_unique_for_overwrite<std::byte[]>(BlockSize));
    return {blocks_.back().get(), BlockSize};
}

PictureStore::PictureStore(std::uint32_t width, std::uint32_t height,
                           std::unique_ptr<BlockSource> blocks)
    : width_(width),
      height_(height),
      blocks_(std::move(blocks)),
      latest_(std::size_t{across()} * down()) {
    latestTiles_.tiles.resize(latest_.size());
}

std::uint32_t PictureStore::across() const noexcept { return (width_ - 1) / TileSide + 1; }
std::uint32_t PictureStore::down() const noexcept { return (height_ - 1) / TileSide + 1; }

std::size_t PictureStore::tilesIn(std::uint32_t width, std::uint32_t height) noexcept {
    return (std::size_t{width - 1} / TileSide + 1) * (std::size_t{height - 1} / TileSide + 1);
}

std::size_t PictureStore::pixelsInTile(std::size_t tile) const noexcept {
    const Area area = areaOf(tile);
    return std::size_t{area.width()} * area.height();
}

Area PictureStore::areaOf(std::size_t tile) const noexcept {
    const auto left = static_cast<std::uint32_t>(tile % across()) * TileSide;
    const auto top = static_cast<std::uint32_t>(tile / across()) * TileSide;
    return {.left = left,
            .top = top,
            .right = std::min(left + TileSide, width_),
            .bottom = std::min(top + TileSide, height_)};
}

std::span<std::byte> PictureStore::pixelsOf(TilePixels& pixels, const Area& tile) {
    return std::span(pixels).first(std::size_t{tile.width()} * tile.height() * Image::BytesPerPixel);
}

// Blinking cursors and hovered buttons go back to how they were, so the same tile often
// comes again.
const std::byte* PictureStore::storeTile(std::span<const std::byte> pixels) {
    packPixels(pixels, packed_);
    const std::string_view packed = asText(packed_);
    const std::uint64_t hash = hashOf(packed_);
    const auto [begin, end] = known_.equal_range(hash);
    const auto same =
        std::find_if(begin, end, [&](const auto& known) { return known.second == packed; });
    if (same != end) {
        return reinterpret_cast<const std::byte*>(same->second.data());
    }
    if (free_.size() < packed.size()) {
        free_ = blocks_->newBlock();
    }
    const std::span<std::byte> place = free_.first(packed.size());
    std::ranges::copy(packed_, place.begin());
    free_ = free_.subspan(packed.size());
    bytesUsed_ += packed.size();
    known_.emplace(hash, asText(place));
    return place.data();
}

StoredPicture PictureStore::add(const Image& image) {
    if (image.width() != width_ || image.height() != height_) {
        throw std::invalid_argument("Every picture of a recording has the same size");
    }
    for (std::size_t i = 0; i < latest_.size(); ++i) {
        const Area tile = areaOf(i);
        const auto pixels = pixelsOf(latest_[i], tile);
        const std::byte*& stored = latestTiles_.tiles[i];
        for (std::uint32_t y = tile.top; y < tile.bottom; ++y) {
            const auto now = rowOf(image.pixels(), area(), tile, y);
            const auto before = rowOf(pixels, tile, tile, y);
            if (std::memcmp(now.data(), before.data(), now.size()) != 0) {
                std::memcpy(before.data(), now.data(), now.size());
                stored = nullptr;
            }
        }
        if (stored == nullptr) {  // new, changed, or there was no room for it last time
            stored = storeTile(pixels);
        }
    }
    return latestTiles_;
}

StoredPicture PictureStore::combine(const StoredPicture& picture, const StoredPicture& source,
                                    const Mask& mask) {
    StoredPicture combined = picture;
    TilePixels buffer;
    TilePixels otherBuffer;
    for (std::size_t i = 0; i < combined.tiles.size(); ++i) {
        const Area tile = areaOf(i);
        const Area painted = overlap(tile, mask.area());
        if (painted.empty() || picture.tiles[i] == source.tiles[i]) {
            continue;
        }
        const auto pixels = pixelsOf(buffer, tile);
        const auto others = pixelsOf(otherBuffer, tile);
        unpackPixels(picture.tiles[i], pixels);
        unpackPixels(source.tiles[i], others);
        for (std::uint32_t y = painted.top; y < painted.bottom; ++y) {
            const auto to = rowOf(pixels, tile, painted, y);
            const auto from = rowOf(others, tile, painted, y);
            for (std::uint32_t x = painted.left; x < painted.right; ++x) {
                if (mask.contains(x, y)) {
                    const std::size_t at = std::size_t{x - painted.left} * Image::BytesPerPixel;
                    std::memcpy(&to[at], &from[at], Image::BytesPerPixel);
                }
            }
        }
        combined.tiles[i] = storeTile(pixels);
    }
    return combined;
}

Area PictureStore::read(const StoredPicture& picture, const Area& part, Image& image,
                        const StoredPicture* before, const Area& stale) const {
    TilePixels buffer;
    Area written;
    for (std::size_t i = 0; i < picture.tiles.size(); ++i) {
        const Area tile = areaOf(i);
        const Area wanted = overlap(tile, part);
        const bool isThere = before != nullptr && before->tiles[i] == picture.tiles[i] &&
                             overlap(tile, stale).empty();
        if (wanted.empty() || isThere) {
            continue;
        }
        written = around(written, wanted);
        const auto pixels = pixelsOf(buffer, tile);
        unpackPixels(picture.tiles[i], pixels);
        for (std::uint32_t y = wanted.top; y < wanted.bottom; ++y) {
            std::ranges::copy(rowOf(pixels, tile, wanted, y),
                              rowOf(image.pixels(), part, wanted, y).begin());
        }
    }
    return written;
}

}  // namespace snip::recorder
