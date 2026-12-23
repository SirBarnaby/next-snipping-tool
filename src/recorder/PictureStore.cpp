#include "recorder/PictureStore.h"

#include "recorder/HashOfBytes.h"
#include "recorder/PixelPacker.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace snip::recorder {
namespace {

// One row of `part`, in pixels that hold all of `whole`.
template <typename Byte>
std::span<Byte> rowOf(std::span<Byte> pixels, const Area& whole, const Area& part, std::uint32_t y) {
    const std::size_t start = std::size_t{y - whole.top} * whole.width() + (part.left - whole.left);
    return pixels.subspan(start * Image::BytesPerPixel,
                          std::size_t{part.width()} * Image::BytesPerPixel);
}

// Does it for every number below `count`, on as many threads as are worth it.
template <typename Work>
void doTogether(std::size_t count, const Work& work) {
    constexpr std::size_t WorthAThread = 32;  // tiles, which take longer than starting one
    const std::size_t helpers = std::min<std::size_t>(count / WorthAThread, std::thread::hardware_concurrency());
    std::atomic<std::size_t> next = 0;
    std::exception_ptr failure;
    std::mutex mutex;
    const auto go = [&] {
        try {
            for (std::size_t i = next++; i < count; i = next++) {
                work(i);
            }
        } catch (...) {
            const std::scoped_lock lock(mutex);
            failure = std::current_exception();
        }
    };
    {
        std::vector<std::jthread> threads;
        for (std::size_t i = 1; i < helpers; ++i) {
            threads.emplace_back(go);
        }
        go();
    }
    if (failure) {
        std::rethrow_exception(failure);
    }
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
      blocks_(std::move(blocks)) {}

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
Tile PictureStore::storeTile(std::span<const std::byte> bytes) {
    const std::string_view packed = asText(bytes);
    const std::uint64_t hash = hashOf(bytes);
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
    std::ranges::copy(bytes, place.begin());
    free_ = free_.subspan(packed.size());
    bytesUsed_ += packed.size();
    known_.emplace(hash, asText(place));
    return place.data();
}

StoredPicture PictureStore::add(const Image& image) {
    if (image.width() != width_ || image.height() != height_) {
        throw std::invalid_argument("Every picture of a recording has the same size");
    }
    if (latest_.empty()) {
        latest_.resize(tilesIn(width_, height_));
        latestTiles_.resize(latest_.size());
    }
    for (std::size_t i = 0; i < latest_.size(); ++i) {
        const Area tile = areaOf(i);
        const auto pixels = pixelsOf(latest_[i], tile);
        Tile& stored = latestTiles_[i];
        for (std::uint32_t y = tile.top; y < tile.bottom; ++y) {
            const auto now = rowOf(image.pixels(), area(), tile, y);
            const auto before = rowOf(pixels, tile, tile, y);
            if (std::memcmp(now.data(), before.data(), now.size()) != 0) {
                std::memcpy(before.data(), now.data(), now.size());
                stored = nullptr;
            }
        }
        if (stored == nullptr) {  // new, changed, or there was no room for it last time
            packPixels(pixels, packed_);
            stored = storeTile(packed_);
        }
    }
    return list(latestTiles_);
}

StoredPicture PictureStore::list(std::span<const Tile> tiles) {
    StoredPicture picture;
    picture.parts.reserve((tiles.size() - 1) / TileLists::PartSize + 1);
    while (!tiles.empty()) {
        TileLists::Part part;
        const auto next = tiles.first(std::min(tiles.size(), TileLists::PartSize));
        std::ranges::copy(next, part.tiles.begin());
        picture.parts.push_back(lists_.keep(part));
        tiles = tiles.subspan(next.size());
    }
    return picture;
}

std::vector<StoredPicture> PictureStore::combine(std::span<const StoredPicture* const> pictures,
                                                 const StoredPicture& source, const Mask& mask) {
    std::vector<StoredPicture> combined;
    combined.reserve(pictures.size());
    for (const StoredPicture* const picture : pictures) {
        combined.push_back(*picture);
    }
    for (std::size_t number = 0; number < source.parts.size(); ++number) {
        NewParts parts;  // most pictures share most of them, so there are few different ones
        for (const StoredPicture* const picture : pictures) {
            parts.try_emplace(picture->parts[number], picture->parts[number]);
        }
        combinePart(parts, number, *source.parts[number], mask);
        for (std::size_t i = 0; i < pictures.size(); ++i) {
            combined[i].parts[number] = parts[pictures[i]->parts[number]];
        }
    }
    return combined;
}

void PictureStore::combinePart(NewParts& parts, std::size_t number, const TileLists::Part& source, const Mask& mask) {
    std::vector<TileLists::Part> results;
    for (std::size_t i = 0; i < TileLists::PartSize && source.tiles[i]; ++i) {
        const std::size_t place = number * TileLists::PartSize + i;
        const Area painted = overlap(areaOf(place), mask.area());
        const std::size_t count = painted.empty() ? 0 : mask.countIn(painted);
        if (count == 0) {
            continue;
        }
        if (results.empty()) {
            for (const auto& [before, after] : parts) {
                results.push_back(*before);
            }
        }
        NewTiles tiles;
        if (count != pixelsInTile(place)) {
            for (const TileLists::Part& each : results) {
                tiles.try_emplace(each.tiles[i], each.tiles[i]);
            }
            combineTile(tiles, place, source.tiles[i], mask);
        }
        for (TileLists::Part& each : results) {
            each.tiles[i] = tiles.empty() ? source.tiles[i] : tiles[each.tiles[i]];
        }
    }
    std::size_t next = 0;
    for (auto& [before, after] : parts) {
        if (next < results.size() && results[next] != *before) {
            after = lists_.keep(results[next]);
        }
        ++next;
    }
}

// Everything that is at one place in one of the pictures.
void PictureStore::combineTile(NewTiles& tiles, std::size_t place, Tile source, const Mask& mask) {
    const Area tile = areaOf(place);
    const Area painted = overlap(tile, mask.area());
    TilePixels buffer;
    const auto others = pixelsOf(buffer, tile);
    unpackPixels(source, others);

    struct Changed {
        Tile from;
        std::vector<std::byte> packed;  // empty if it looks the same as before
    };
    std::vector<Changed> changed;
    for (const auto& [before, after] : tiles) {
        if (before != source) {
            changed.push_back({.from = before, .packed = {}});
        }
    }
    doTogether(changed.size(), [&](std::size_t i) {
        TilePixels mixed;
        const auto pixels = pixelsOf(mixed, tile);
        unpackPixels(changed[i].from, pixels);
        bool isOther = false;
        for (std::uint32_t y = painted.top; y < painted.bottom; ++y) {
            const auto to = rowOf(pixels, tile, painted, y);
            const auto from = rowOf(others, tile, painted, y);
            for (std::uint32_t x = painted.left; x < painted.right; ++x) {
                if (mask.contains(x, y)) {
                    const std::size_t at = std::size_t{x - painted.left} * Image::BytesPerPixel;
                    isOther = isOther || std::memcmp(&to[at], &from[at], Image::BytesPerPixel) != 0;
                    std::memcpy(&to[at], &from[at], Image::BytesPerPixel);
                }
            }
        }
        if (isOther) {
            packPixels(pixels, changed[i].packed);
        }
    });
    for (const Changed& each : changed) {  // one after the other, because they go into one place
        if (!each.packed.empty()) {
            tiles[each.from] = storeTile(each.packed);
        }
    }
}

Area PictureStore::read(const StoredPicture& picture, const Area& part, Image& image,
                        const StoredPicture* before, const Area& stale) const {
    TilePixels buffer;
    Area written;
    const std::size_t tiles = tilesIn(width_, height_);
    for (std::size_t i = 0; i < tiles; ++i) {
        const Area tile = areaOf(i);
        const Area wanted = overlap(tile, part);
        const bool isThere = before != nullptr && before->tile(i) == picture.tile(i) &&
                             overlap(tile, stale).empty();
        if (wanted.empty() || isThere) {
            continue;
        }
        written = around(written, wanted);
        const auto pixels = pixelsOf(buffer, tile);
        unpackPixels(picture.tile(i), pixels);
        for (std::uint32_t y = wanted.top; y < wanted.bottom; ++y) {
            std::ranges::copy(rowOf(pixels, tile, wanted, y),
                              rowOf(image.pixels(), part, wanted, y).begin());
        }
    }
    return written;
}

}  // namespace snip::recorder
