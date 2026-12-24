#include "Check.h"
#include "GifSamples.h"
#include "recorder/PictureStore.h"
#include "recorder/Tiles.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::recorder::Area;
using snip::recorder::overlap;
using snip::recorder::Patch;
using snip::recorder::PictureStore;
using snip::recorder::StoredPicture;
using snip::recorder::TileGrid;
using snip::recorder::TileSet;

namespace {

constexpr TileGrid Grid{.width = 200, .height = 130};  // 4 by 3 tiles, the last ones 8 wide and 2 high

Area randomArea(Random& random, const TileGrid& grid) {
    const std::uint32_t left = random.below(grid.width);
    const std::uint32_t top = random.below(grid.height);
    return {.left = left,
            .top = top,
            .right = left + 1 + random.below(random.below(3) == 0 ? grid.width - left : 9),
            .bottom = top + 1 + random.below(random.below(3) == 0 ? grid.height - top : 9)};
}

Image noise(Random& random, const TileGrid& grid = Grid) {
    return paint(grid.width, grid.height, [&](auto, auto) { return random.color(); });
}

void cutsAPicture() {
    CHECK(Grid.across() == 4 && Grid.down() == 3 && Grid.count() == 12);
    CHECK((Grid.areaOf(0) == Area{0, 0, 64, 64}) && (Grid.areaOf(5) == Area{64, 64, 128, 128}));
    CHECK((Grid.areaOf(11) == Area{192, 128, 200, 130}) && Grid.pixelsIn(11) == 16);
    constexpr TileGrid Exact{.width = 128, .height = 64};
    CHECK(Exact.count() == 2 && Exact.pixelsIn(1) == 64 * 64);
}

void knowsWhatAnAreaTouches() {
    const auto touchedBy = [](const Area& area) {
        TileSet set(Grid);
        set.add(area);
        std::vector<std::size_t> tiles;
        for (std::size_t i = 0; i < Grid.count(); ++i) {
            if (set.has(i)) {
                tiles.push_back(i);
            }
        }
        CHECK(tiles.size() == set.count());
        return tiles;
    };
    using Tiles = std::vector<std::size_t>;
    CHECK((touchedBy({0, 0, 1, 1}) == Tiles{0}));
    CHECK((touchedBy({0, 0, 64, 64}) == Tiles{0}));
    CHECK((touchedBy({63, 63, 65, 65}) == Tiles{0, 1, 4, 5}));  // where four of them meet
    CHECK((touchedBy({199, 129, 200, 130}) == Tiles{11}));
    CHECK((touchedBy({190, 10, 5000, 11}) == Tiles{2, 3}));  // goes on outside
    CHECK(touchedBy({10, 10, 10, 20}).empty() && touchedBy({200, 0, 210, 10}).empty());
}

// The areas are the tiles again, each pixel once.
void namesItsTilesAsAreas() {
    Random random(3);
    CHECK(TileSet(Grid).areas().empty() && TileSet().areas().empty());
    CHECK((TileSet::all(Grid).areas() == std::vector{Area{0, 0, 200, 130}}));
    for (int round = 0; round < 300; ++round) {
        const TileGrid grid{.width = 1 + random.below(700), .height = 1 + random.below(500)};
        TileSet set(grid);
        for (std::uint32_t i = random.below(12); i > 0; --i) {
            set.add(randomArea(random, grid));
        }
        std::vector<int> covered(grid.count());
        std::size_t pixels = 0;
        for (const Area& area : set.areas()) {
            pixels += std::size_t{area.width()} * area.height();
            for (std::size_t tile = 0; tile < grid.count(); ++tile) {
                const Area here = grid.areaOf(tile);
                const Area both = overlap(here, area);
                if (!both.empty()) {
                    CHECK(both == here);
                    ++covered[tile];
                }
            }
        }
        std::size_t wanted = 0;
        for (std::size_t tile = 0; tile < grid.count(); ++tile) {
            CHECK(covered[tile] == (set.has(tile) ? 1 : 0));
            wanted += set.has(tile) ? grid.pixelsIn(tile) : 0;
        }
        CHECK(pixels == wanted);
    }
}

void putsSetsTogether() {
    TileSet one(Grid);
    one.add({0, 0, 10, 10});
    TileSet other(Grid);
    other.add({0, 0, 70, 10});
    one.add(other);
    CHECK(one.count() == 2 && one.has(0) && one.has(1));
    TileSet none;
    none.add(TileSet{});
    CHECK(none.empty());
    none.add(one);
    CHECK(none.count() == 2 && none.grid() == Grid);
    one.add(TileSet{});
    CHECK(one.count() == 2);
    TileSet stranger({.width = 10, .height = 10});
    stranger.add({0, 0, 1, 1});
    CHECK(throws<std::invalid_argument>([&] { one.add(stranger); }));
}

// Pictures one after the other, of which only what changed goes into the store. What an older patch
// has gets lost only where a newer one has it too.
void leavesNothingOutOfAPicture() {
    Random random(5);
    for (int round = 0; round < 60; ++round) {
        PictureStore patched(Grid.width, Grid.height);
        PictureStore whole(Grid.width, Grid.height);
        Image screen = noise(random);
        CHECK(sameColors(patchOf(screen).toImage(), screen));
        (void)patched.add(patchOf(screen));
        (void)whole.add(screen);
        for (int step = 0; step < 12; ++step) {
            Patch latest;
            for (std::uint32_t left = 1 + random.below(4); left > 0; --left) {  // none of these but the last is stored
                TileSet tiles(Grid);
                for (std::uint32_t i = random.below(3); i > 0; --i) {
                    const Area area = randomArea(random, Grid);
                    tiles.add(area);
                    const Area inside = overlap(area, {.right = Grid.width, .bottom = Grid.height});
                    for (std::uint32_t y = inside.top; y < inside.bottom; ++y) {
                        for (std::uint32_t x = inside.left; x < inside.right; ++x) {
                            setColor(screen, x, y, random.color());
                        }
                    }
                }
                Patch newer;
                newer.begin(tiles);
                for (const Area& area : newer.tiles().areas()) {
                    newer.fill(area, &screen.row(area.top)[std::size_t{area.left} * Image::BytesPerPixel], screen.stride());
                }
                newer.addOlder(latest);
                latest = std::move(newer);
            }
            if (latest.tiles().empty()) {
                continue;
            }
            const StoredPicture mine = patched.add(latest);
            const StoredPicture reference = whole.add(screen);
            Image shown(Grid.width, Grid.height);
            (void)patched.read(mine, patched.area(), shown);
            CHECK(sameColors(shown, screen));
            (void)whole.read(reference, whole.area(), shown);
            CHECK(sameColors(shown, screen));
        }
        CHECK(patched.bytesUsed() == whole.bytesUsed());  // equal tiles are found all the same
    }
}

void refusesWhatDoesNotFit() {
    PictureStore store(Grid.width, Grid.height);
    TileSet some(Grid);
    some.add({0, 0, 1, 1});
    Patch part;
    part.begin(some);
    CHECK(throws<std::invalid_argument>([&] { (void)store.add(part); }));  // nothing is there that it could change
    CHECK(throws<std::invalid_argument>([&] { (void)store.add(patchOf(plain(10, 10, 1))); }));
    CHECK(throws<std::invalid_argument>([&] { part.fill(plain(10, 10, 1)); }));
    CHECK(throws<std::logic_error>([&] { (void)part.toImage(); }));
    (void)store.add(plain(Grid.width, Grid.height, 7));
    part.fill(plain(Grid.width, Grid.height, 8));
    const StoredPicture mixed = store.add(part);
    Image shown(Grid.width, Grid.height);
    (void)store.read(mixed, store.area(), shown);
    CHECK(colorAt(shown, 10, 10) == 8 && colorAt(shown, 100, 10) == 7);
}

// The screen's alpha means nothing, and two pictures that differ only there are the same.
void makesEverythingOpaque() {
    Image image = plain(Grid.width, Grid.height, 0x123456);
    PictureStore store(Grid.width, Grid.height);
    const StoredPicture first = store.add(image);
    for (std::size_t i = 3; i < image.pixels().size(); i += 4) {
        image.pixels()[i] = static_cast<std::byte>(i % 251);
    }
    CHECK(store.add(image) == first && patchOf(image).toImage().isOpaque());
}

}  // namespace

int main() {
    cutsAPicture();
    knowsWhatAnAreaTouches();
    namesItsTilesAsAreas();
    putsSetsTogether();
    leavesNothingOutOfAPicture();
    refusesWhatDoesNotFit();
    makesEverythingOpaque();
    return checkResult();
}
