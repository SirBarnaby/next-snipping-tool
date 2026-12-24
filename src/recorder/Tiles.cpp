#include "recorder/Tiles.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace snip::recorder {

TileSet TileSet::all(const TileGrid& grid) {
    TileSet set;
    set.grid_ = grid;
    set.has_.assign(grid.count(), true);
    set.count_ = grid.count();
    return set;
}

void TileSet::add(std::size_t tile) {
    if (!has_[tile]) {
        has_[tile] = true;
        ++count_;
    }
}

void TileSet::add(const Area& area) {
    const Area inside = overlap(area, {.right = grid_.width, .bottom = grid_.height});
    if (inside.empty()) {
        return;
    }
    constexpr std::uint32_t Side = TileGrid::Side;
    for (std::uint32_t y = inside.top / Side; y <= (inside.bottom - 1) / Side; ++y) {
        for (std::uint32_t x = inside.left / Side; x <= (inside.right - 1) / Side; ++x) {
            add(std::size_t{y} * grid_.across() + x);
        }
    }
}

void TileSet::add(const TileSet& others) {
    if (others.empty()) {
        return;
    }
    if (empty()) {
        *this = others;
        return;
    }
    if (others.grid_ != grid_) {
        throw std::invalid_argument("Tiles of another picture");
    }
    for (std::size_t tile = 0; tile < has_.size(); ++tile) {
        if (others.has_[tile]) {
            add(tile);
        }
    }
}

// Tiles beside each other become one area, and it goes on down as long as the row below has the same.
std::vector<Area> TileSet::areas() const {
    std::vector<Area> all;
    std::vector<std::size_t> open;  // which of them reach the row that is being looked at
    const std::uint32_t across = grid_.across();
    for (std::uint32_t y = 0; y < grid_.down(); ++y) {
        std::vector<std::size_t> here;
        for (std::uint32_t x = 0; x < across; ++x) {
            const std::size_t row = std::size_t{y} * across;
            if (!has_[row + x]) {
                continue;
            }
            const std::uint32_t first = x;
            while (x + 1 < across && has_[row + x + 1]) {
                ++x;
            }
            const Area run = around(grid_.areaOf(row + first), grid_.areaOf(row + x));
            const auto above = std::ranges::find_if(open, [&](std::size_t each) {
                return all[each].left == run.left && all[each].right == run.right;
            });
            if (above != open.end()) {
                all[*above].bottom = run.bottom;
                here.push_back(*above);
            } else {
                here.push_back(all.size());
                all.push_back(run);
            }
        }
        open = std::move(here);
    }
    return all;
}

void Patch::begin(TileSet tiles) {
    tiles_ = std::move(tiles);
    places_.assign(tiles_.grid().count(), 0);
    std::size_t next = 0;
    for (std::size_t tile = 0; tile < places_.size(); ++tile) {
        if (tiles_.has(tile)) {
            places_[tile] = next++;
        }
    }
    pixels_.resize(next * TileGrid::MostBytes);
}

std::span<const std::byte> Patch::pixelsOf(std::size_t tile) const {
    return std::span(pixels_).subspan(places_[tile] * TileGrid::MostBytes,
                                      tiles_.grid().pixelsIn(tile) * Image::BytesPerPixel);
}

std::span<std::byte> Patch::roomFor(std::size_t tile) {
    return std::span(pixels_).subspan(places_[tile] * TileGrid::MostBytes,
                                      tiles_.grid().pixelsIn(tile) * Image::BytesPerPixel);
}

void Patch::fill(const Area& area, const std::byte* rows, std::size_t stride) {
    TileSet touched(tiles_.grid());
    touched.add(area);
    for (std::size_t tile = 0; tile < places_.size(); ++tile) {
        if (!touched.has(tile) || !tiles_.has(tile)) {
            continue;
        }
        const Area whole = tiles_.grid().areaOf(tile);
        const Area part = overlap(whole, area);
        const std::span<std::byte> room = roomFor(tile);
        for (std::uint32_t y = part.top; y < part.bottom; ++y) {
            const std::byte* const from = rows + std::size_t{y - area.top} * stride + std::size_t{part.left - area.left} * Image::BytesPerPixel;
            std::byte* const to = &room[(std::size_t{y - whole.top} * whole.width() + (part.left - whole.left)) * Image::BytesPerPixel];
            for (std::size_t x = 0; x < part.width(); ++x) {
                std::uint32_t pixel = 0;
                std::memcpy(&pixel, from + x * Image::BytesPerPixel, sizeof pixel);
                pixel |= 0xFF000000U;
                std::memcpy(to + x * Image::BytesPerPixel, &pixel, sizeof pixel);
            }
        }
    }
}

void Patch::fill(const Image& whole) {
    if (whole.width() != tiles_.grid().width || whole.height() != tiles_.grid().height) {
        throw std::invalid_argument("An image of another size");
    }
    fill({.right = whole.width(), .bottom = whole.height()}, whole.pixels().data(), whole.stride());
}

void Patch::addOlder(const Patch& older) {
    if (tiles_.empty()) {
        *this = older;
        return;
    }
    TileSet more = older.tiles_;
    more.add(tiles_);
    std::size_t next = tiles_.count();
    pixels_.resize(more.count() * TileGrid::MostBytes);
    for (std::size_t tile = 0; tile < places_.size(); ++tile) {
        if (more.has(tile) && !tiles_.has(tile)) {
            places_[tile] = next++;
            std::ranges::copy(older.pixelsOf(tile), roomFor(tile).begin());
        }
    }
    tiles_ = std::move(more);
}

Image Patch::toImage() const {
    const TileGrid& grid = tiles_.grid();
    if (tiles_.count() != grid.count()) {
        throw std::logic_error("Only a part of the picture is here");
    }
    Image image(grid.width, grid.height);
    for (std::size_t tile = 0; tile < places_.size(); ++tile) {
        const Area area = grid.areaOf(tile);
        const std::span<const std::byte> pixels = pixelsOf(tile);
        const std::size_t rowBytes = std::size_t{area.width()} * Image::BytesPerPixel;
        for (std::uint32_t y = 0; y < area.height(); ++y) {
            std::ranges::copy(pixels.subspan(y * rowBytes, rowBytes),
                              image.row(area.top + y).begin() + std::size_t{area.left} * Image::BytesPerPixel);
        }
    }
    return image;
}

}  // namespace snip::recorder
