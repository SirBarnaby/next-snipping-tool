#include "recorder/PictureStore.h"

#include "recorder/PixelPacker.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace snip::recorder {
namespace {

constexpr std::size_t BlockSize = std::size_t{16} << 20;

std::uint64_t hashOf(std::span<const std::byte> bytes) {
    return std::hash<std::string_view>{}(
        {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
}

std::size_t tileBytes(const Area& tile) {
    return std::size_t{tile.width()} * tile.height() * Image::BytesPerPixel;
}

template <typename Byte>
std::span<Byte> partOfRow(std::span<Byte> pixels, std::size_t stride, const Area& area,
                          std::uint32_t y) {
    return pixels.subspan(y * stride + area.left * Image::BytesPerPixel,
                          area.width() * Image::BytesPerPixel);
}

}  // namespace

std::span<std::byte> HeapBlocks::newBlock(std::size_t size) {
    blocks_.push_back(std::make_unique_for_overwrite<std::byte[]>(size));
    return {blocks_.back().get(), size};
}

PictureStore::PictureStore(std::uint32_t width, std::uint32_t height,
                           std::unique_ptr<BlockSource> blocks)
    : blocks_(std::move(blocks)), latest_(width, height) {
    latestTiles_.tiles.resize(std::size_t{across()} * down());
}

std::uint32_t PictureStore::across() const noexcept { return (width() - 1) / TileSide + 1; }
std::uint32_t PictureStore::down() const noexcept { return (height() - 1) / TileSide + 1; }

Area PictureStore::areaOf(std::size_t tile) const noexcept {
    const auto left = static_cast<std::uint32_t>(tile % across()) * TileSide;
    const auto top = static_cast<std::uint32_t>(tile / across()) * TileSide;
    return {.left = left,
            .top = top,
            .right = std::min(left + TileSide, width()),
            .bottom = std::min(top + TileSide, height())};
}

// Blinking cursors and hovered buttons go back to how they were, so the same tile often
// comes again.
template <typename RowOf>
const std::byte* PictureStore::storeTile(const Area& tile, RowOf&& rowOf) {
    packed_.clear();
    PixelPacker packer;
    for (std::uint32_t y = tile.top; y < tile.bottom; ++y) {
        packer.pack(rowOf(y), packed_);
    }
    packer.finish(packed_);

    const std::uint64_t hash = hashOf(packed_);
    const auto [begin, end] = known_.equal_range(hash);
    const auto same = std::find_if(begin, end, [this](const auto& entry) {
        const Known& known = entry.second;
        return known.size == packed_.size() &&
               std::memcmp(known.tile, packed_.data(), packed_.size()) == 0;
    });
    if (same != end) {
        return same->second.tile;
    }
    std::byte* const place = room(packed_.size());
    std::ranges::copy(packed_, place);
    known_.emplace(hash, Known{place, packed_.size()});
    return place;
}

StoredPicture PictureStore::add(const Image& image) {
    if (image.width() != width() || image.height() != height()) {
        throw std::invalid_argument("Every picture of a recording has the same size");
    }
    for (std::size_t i = 0; i < latestTiles_.tiles.size(); ++i) {
        const Area tile = areaOf(i);
        const std::byte*& stored = latestTiles_.tiles[i];
        if (!takeChanges(tile, image) && stored != nullptr) {
            continue;
        }
        stored = nullptr;  // in case there is no room
        stored = storeTile(tile, [&](std::uint32_t y) {
            return partOfRow(std::as_const(latest_).pixels(), latest_.stride(), tile, y);
        });
    }
    return latestTiles_;
}

StoredPicture PictureStore::combine(const StoredPicture& picture, const StoredPicture& source,
                                    const Mask& mask) {
    StoredPicture combined = picture;
    TilePixels pixels;
    TilePixels others;
    for (std::size_t i = 0; i < combined.tiles.size(); ++i) {
        const Area tile = areaOf(i);
        const Area painted = overlap(tile, mask.area());
        if (painted.empty() || picture.tiles[i] == source.tiles[i]) {
            continue;
        }
        readTile(picture.tiles[i], tile, pixels);
        readTile(source.tiles[i], tile, others);
        for (std::uint32_t y = painted.top; y < painted.bottom; ++y) {
            for (std::uint32_t x = painted.left; x < painted.right; ++x) {
                if (mask.contains(x, y)) {
                    const std::size_t at = (std::size_t{y - tile.top} * tile.width() + (x - tile.left)) *
                                           Image::BytesPerPixel;
                    std::memcpy(&pixels[at], &others[at], Image::BytesPerPixel);
                }
            }
        }
        const std::size_t stride = tile.width() * Image::BytesPerPixel;
        combined.tiles[i] = storeTile(tile, [&](std::uint32_t y) {
            return std::span<const std::byte>(pixels).subspan((y - tile.top) * stride, stride);
        });
    }
    return combined;
}

void PictureStore::read(const StoredPicture& picture, const Area& part, Image& image) const {
    readChanges(nullptr, picture, part, image);
}

void PictureStore::readChanges(const StoredPicture* before, const StoredPicture& picture,
                               const Area& part, Image& image) const {
    TilePixels pixels;
    for (std::size_t i = 0; i < picture.tiles.size(); ++i) {
        const Area tile = areaOf(i);
        const Area wanted = overlap(tile, part);
        const bool isThere = before != nullptr && before->tiles[i] == picture.tiles[i];
        if (wanted.empty() || isThere) {
            continue;
        }
        readTile(picture.tiles[i], tile, pixels);
        const std::size_t tileStride = tile.width() * Image::BytesPerPixel;
        for (std::uint32_t y = wanted.top; y < wanted.bottom; ++y) {
            const auto from = std::span(pixels).subspan(
                (y - tile.top) * tileStride + (wanted.left - tile.left) * Image::BytesPerPixel,
                wanted.width() * Image::BytesPerPixel);
            const auto to = image.pixels().subspan(
                (y - part.top) * image.stride() + (wanted.left - part.left) * Image::BytesPerPixel);
            std::ranges::copy(from, to.begin());
        }
    }
}

void PictureStore::readTile(const std::byte* packed, const Area& tile, TilePixels& pixels) const {
    PixelUnpacker(packed).unpack(std::span(pixels).first(tileBytes(tile)));
}

bool PictureStore::takeChanges(const Area& tile, const Image& image) {
    bool changed = false;
    for (std::uint32_t y = tile.top; y < tile.bottom; ++y) {
        const auto now = partOfRow(image.pixels(), image.stride(), tile, y);
        const auto before = partOfRow(latest_.pixels(), latest_.stride(), tile, y);
        if (std::memcmp(now.data(), before.data(), now.size()) != 0) {
            std::memcpy(before.data(), now.data(), now.size());
            changed = true;
        }
    }
    return changed;
}

std::byte* PictureStore::room(std::size_t size) {
    if (free_.size() < size) {
        free_ = blocks_->newBlock(std::max(BlockSize, size));
    }
    std::byte* const start = free_.data();
    free_ = free_.subspan(size);
    bytesUsed_ += size;
    return start;
}

}  // namespace snip::recorder
