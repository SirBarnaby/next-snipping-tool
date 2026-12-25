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

// Does it for every number below `count`, on as many threads as are worth it, but not more than `most`.
template <typename Work>
void doTogether(std::size_t count, std::size_t most, const Work& work) {
    constexpr std::size_t WorthAThread = 32;  // tiles, which take longer than starting one
    const std::size_t threadCount = std::min(count / WorthAThread, most);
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
        for (std::size_t i = 1; i < threadCount; ++i) {
            threads.emplace_back(go);
        }
        go();
    }
    if (failure) {
        std::rethrow_exception(failure);
    }
}

// Assigning {} would only empty it, and it would keep all of its memory.
template <typename Kept>
void letGoOf(Kept& kept) {
    Kept().swap(kept);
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
    : grid_{.width = width, .height = height},
      blocks_(std::move(blocks)) {}

std::span<std::byte> PictureStore::pixelsOf(TilePixels& pixels, const Area& tile) {
    return std::span(pixels).first(std::size_t{tile.width()} * tile.height() * Image::BytesPerPixel);
}

// Blinking cursors and hovered buttons go back to how they were, so the same tile often
// comes again.
Tile PictureStore::storeTile(std::span<const std::byte> bytes) { return storeTile(bytes, hashOf(bytes)); }

Tile PictureStore::storeTile(std::span<const std::byte> bytes, std::uint64_t hash) {
    const std::string_view packed = asText(bytes);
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

StoredPicture PictureStore::add(const Patch& patch) {
    if (patch.tiles().grid() != grid_) {
        throw std::invalid_argument("Every picture of a recording has the same size");
    }
    if (latest_.empty()) {
        if (patch.tiles().count() != grid_.count()) {
            throw std::invalid_argument("The first picture has to be a whole one");
        }
        latest_.resize(grid_.count());
        latestTiles_.resize(grid_.count());
    }
    std::vector<std::size_t> places;
    for (std::size_t i = 0; i < latest_.size(); ++i) {
        if (patch.tiles().has(i) || latestTiles_[i] == nullptr) {
            places.push_back(i);
        }
    }
    std::mutex storing;
    // The other half of the processor is for whatever is being recorded.
    doTogether(places.size(), std::thread::hardware_concurrency() / 2, [&](std::size_t next) {
        const std::size_t i = places[next];
        Tile& stored = latestTiles_[i];
        if (patch.tiles().has(i)) {
            const auto now = patch.pixelsOf(i);
            const auto before = std::span(latest_[i]).first(now.size());
            if (std::memcmp(now.data(), before.data(), now.size()) != 0) {
                std::memcpy(before.data(), now.data(), now.size());
                stored = nullptr;
            }
        }
        if (stored == nullptr) {  // new, changed, or there was no room for it last time
            std::vector<std::byte> packed;
            packPixels(std::span(latest_[i]).first(grid_.pixelsIn(i) * Image::BytesPerPixel), packed);
            const std::uint64_t hash = hashOf(packed);
            const std::scoped_lock lock(storing);
            stored = storeTile(packed, hash);
        }
    });
    return list(latestTiles_);
}

StoredPicture PictureStore::add(const Image& image) {
    Patch whole;
    whole.begin(TileSet::all(grid_));
    whole.fill(image);
    return add(whole);
}

StoredPicture PictureStore::paint(const StoredPicture& picture, const Area& area, const Image& part) {
    if (area.empty() || overlap(area, this->area()) != area || part.width() != area.width() || part.height() != area.height()) {
        throw std::invalid_argument("Something of this size can't be put there");
    }
    std::vector<Tile> tiles(grid_.count());
    TilePixels buffer;
    std::vector<std::byte> packed;
    for (std::size_t i = 0; i < tiles.size(); ++i) {
        tiles[i] = picture.tile(i);
        const Area tile = grid_.areaOf(i);
        const Area painted = overlap(tile, area);
        if (painted.empty()) {
            continue;
        }
        const auto pixels = pixelsOf(buffer, tile);
        unpackPixels(tiles[i], pixels);
        for (std::uint32_t y = painted.top; y < painted.bottom; ++y) {
            std::ranges::copy(rowOf(part.pixels(), area, painted, y), rowOf(pixels, tile, painted, y).begin());
        }
        packPixels(pixels, packed);
        tiles[i] = storeTile(packed);
    }
    return list(tiles);
}

void PictureStore::rest() noexcept {
    letGoOf(latest_);
    letGoOf(latestTiles_);
    letGoOf(known_);
    lists_.rest();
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
        const Area painted = overlap(grid_.areaOf(place), mask.area());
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
        if (count != grid_.pixelsIn(place)) {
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
    const Area tile = grid_.areaOf(place);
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
    doTogether(changed.size(), std::thread::hardware_concurrency(), [&](std::size_t i) {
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
    const std::size_t tiles = grid_.count();
    for (std::size_t i = 0; i < tiles; ++i) {
        const Area tile = grid_.areaOf(i);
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
