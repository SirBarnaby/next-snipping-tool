#include "Check.h"
#include "GifSamples.h"
#include "OwnLoad.h"
#include "recorder/PictureStore.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::recorder::Area;
using snip::recorder::HeapBlocks;
using snip::recorder::Mask;
using snip::recorder::PictureStore;
using snip::recorder::StoredPicture;

namespace {

// Noise, flat parts, small steps and single colors, side by side.
Image mixedPicture(Random& random, std::uint32_t width, std::uint32_t height) {
    const Rgb flat = random.color();
    return paint(width, height, [&](std::uint32_t x, std::uint32_t y) -> Rgb {
        switch ((x / 13 + y / 7) % 4) {
            case 0: return random.color();
            case 1: return flat;
            case 2: return (x * 3 % 256) << 16 | (x * 2 % 256) << 8 | (y + x) % 256;
            default: return random.below(3) * 0x10203;
        }
    });
}

void givesBackEveryPicture() {
    Random random(5);
    for (const std::uint32_t width : {1U, 63U, 64U, 65U, 200U}) {
        for (const std::uint32_t height : {1U, 64U, 129U}) {
            PictureStore store(width, height);
            std::vector<Image> images;
            std::vector<StoredPicture> stored;
            for (int i = 0; i < 6; ++i) {
                images.push_back(i % 3 == 2 ? images.front() : mixedPicture(random, width, height));
                stored.push_back(store.add(images.back()));
            }
            Image read(width, height);
            for (std::size_t i = 0; i < images.size(); ++i) {
                store.read(stored[i], store.area(), read);
                CHECK(sameColors(read, images[i]));
                CHECK(read.pixels()[3] == std::byte{0xFF});
            }
            CHECK(stored[2] == stored[0]);
        }
    }
}

void canStillBeReadWhileItRests() {
    Random random(7);
    PictureStore store(200, 129);
    const Image first = mixedPicture(random, 200, 129);
    const Image second = mixedPicture(random, 200, 129);
    const StoredPicture stored = store.add(first);
    store.rest();
    Image read(200, 129);
    store.read(stored, store.area(), read);
    CHECK(sameColors(read, first));
    snip::recorder::Patch part;
    snip::recorder::TileSet one(store.grid());
    one.add({.left = 0, .top = 0, .right = 1, .bottom = 1});
    part.begin(one);
    CHECK(throws<std::invalid_argument>([&] { (void)store.add(part); }));  // it doesn't know the rest any more
    const StoredPicture later = store.add(second);
    store.read(later, store.area(), read);
    CHECK(sameColors(read, second));
    store.read(stored, store.area(), read);
    CHECK(sameColors(read, first));
}

// A recording that is kept for Edit needs its pictures and nothing else. While it was made the store had a whole
// one of them in memory.
void holdsLittleWhileItRests() {
    Image picture = plain(3840, 2160, 0x202020);
    PictureStore store(3840, 2160);
    std::vector<StoredPicture> all;
    for (Rgb color = 0; color < 40; ++color) {
        setColor(picture, 5, color);
        all.push_back(store.add(picture));
    }
    const double before = privateMb();
    store.rest();
    const double after = privateMb();
    std::printf("a store at rest: %.1f MB less\n", before - after);
#ifndef __SANITIZE_ADDRESS__  // which keeps freed memory for a while, to find whoever still uses it
    constexpr double PictureMb = 3840.0 * 2160 * 4 / 1024 / 1024;
    CHECK(before - after > PictureMb * 0.95);
#endif
    Image read(3840, 2160);
    store.read(all.back(), store.area(), read);
    CHECK(sameColors(read, picture));
}

void keepsTheSameTileOnce() {
    Random random(6);
    PictureStore store(640, 384);
    const Image one = mixedPicture(random, 640, 384);
    Image other = one;
    setColor(other, 100 * 640 + 200, 0x123456);

    const StoredPicture first = store.add(one);
    const auto afterOne = store.bytesUsed();
    CHECK(store.add(one) == first);
    CHECK(store.bytesUsed() == afterOne);

    const StoredPicture second = store.add(other);
    const auto afterOther = store.bytesUsed();
    CHECK(afterOther - afterOne < 64 * 64 * 4 + 1);
    std::size_t changed = 0;
    for (std::size_t i = 0; i < store.grid().count(); ++i) {
        changed += first.tile(i) != second.tile(i) ? 1U : 0U;
    }
    CHECK(changed == 1);

    CHECK(store.add(one) == first);
    CHECK(store.bytesUsed() == afterOther);
}

// So that a step of an edit costs little, however many frames there are.
void sharesTheListsOfTiles() {
    Random random(3);
    PictureStore store(1000, 700);  // 176 tiles
    Image image = mixedPicture(random, 1000, 700);
    const StoredPicture first = store.add(image);
    CHECK(first.parts.size() == 6 && first.tile(175) != nullptr);
    setColor(image, 500, 650, 0x654321);
    const StoredPicture second = store.add(image);
    std::size_t others = 0;
    for (std::size_t i = 0; i < first.parts.size(); ++i) {
        others += first.parts[i] != second.parts[i] ? 1U : 0U;
    }
    CHECK(others == 1);

    std::vector<snip::recorder::Tile> tiles;
    for (std::size_t i = 0; i < 176; ++i) {
        tiles.push_back(second.tile(i));
    }
    CHECK(store.list(tiles) == second);

    // The same stroke in both changes a part that they share only once.
    Mask mask(1000, 700);
    mask.paint({10, 10}, {50, 10}, 20);
    Image dark = image;
    std::ranges::fill(dark.pixels(), std::byte{0});
    const StoredPicture source = store.add(dark);
    const auto combined = store.combine(std::array{&first, &second}, source, mask);
    CHECK(combined[0].parts[0] == combined[1].parts[0] && combined[0].parts[0] != first.parts[0]);
    CHECK(combined[0].parts[5] == first.parts[5] && combined[1].parts[5] == second.parts[5]);
}

// A picture of this size is stored on several threads, which may come across the same tile at once.
void keepsATileOnceAlsoIfItIsAllOver() {
    constexpr std::uint32_t Tile = 64;
    constexpr std::uint32_t Kinds = 10;
    Random random(13);
    const Image kinds = mixedPicture(random, Kinds * Tile, Tile);
    PictureStore few(Kinds * Tile, Tile);
    (void)few.add(kinds);

    const Image large = paint(768, 768, [&](std::uint32_t x, std::uint32_t y) {
        const std::uint32_t kind = (y / Tile * (768 / Tile) + x / Tile) / 4 % Kinds;  // four in a row are the same
        return colorAt(kinds, kind * Tile + x % Tile, y % Tile);
    });
    Image read(768, 768);
    for (int i = 0; i < 20; ++i) {  // a new store each time, because only its first picture has new tiles
        PictureStore store(768, 768);
        store.read(store.add(large), store.area(), read);
        CHECK(sameColors(read, large) && store.bytesUsed() == few.bytesUsed());
    }
}

void packsFlatPicturesSmall() {
    PictureStore store(1920, 1080);
    (void)store.add(plain(1920, 1080, 0xF2F2F2));
    CHECK(store.bytesUsed() < 500);
}

void staysReadableWhenFull() {
    Random random(7);
    PictureStore store(1000, 1000, std::make_unique<LittleRoom>(std::size_t{16} << 20));
    std::vector<Image> images;
    std::vector<StoredPicture> stored;
    CHECK(throws<std::bad_alloc>([&] {
        for (int i = 0; i < 20; ++i) {
            images.push_back(paint(1000, 1000, [&](auto, auto) { return random.color(); }));
            stored.push_back(store.add(images.back()));
        }
    }));
    CHECK(stored.size() == 4);  // 16 MB hold four pictures that don't pack at all
    Image read(1000, 1000);
    for (std::size_t i = 0; i < stored.size(); ++i) {
        store.read(stored[i], store.area(), read);
        CHECK(sameColors(read, images[i]));
    }
}

void readsAPart() {
    Random random(8);
    PictureStore store(300, 200);
    const Image one = mixedPicture(random, 300, 200);
    const Image other = mixedPicture(random, 300, 200);
    const StoredPicture storedOne = store.add(one);
    const StoredPicture storedOther = store.add(other);
    for (const Area part : {Area{0, 0, 300, 200}, Area{63, 64, 129, 65}, Area{299, 199, 300, 200},
                            Area{70, 70, 80, 90}}) {
        const auto expected = [&](const Image& image) {
            return paint(part.width(), part.height(), [&](std::uint32_t x, std::uint32_t y) {
                return colorAt(image, part.left + x, part.top + y);
            });
        };
        Image read(part.width(), part.height());
        store.read(storedOne, part, read);
        CHECK(sameColors(read, expected(one)));
        store.read(storedOther, part, read, &storedOne);
        CHECK(sameColors(read, expected(other)));
        store.read(storedOther, part, read, &storedOther);
        CHECK(sameColors(read, expected(other)));
    }
}

void combinesWhereTheMaskIsPainted() {
    Random random(9);
    PictureStore store(300, 200);
    const Image one = mixedPicture(random, 300, 200);
    const Image other = mixedPicture(random, 300, 200);
    const StoredPicture storedOne = store.add(one);
    const StoredPicture storedOther = store.add(other);
    Mask mask(300, 200);
    const auto combine = [&](const StoredPicture& picture, const StoredPicture& source) {
        const std::array pictures{&picture};
        return store.combine(pictures, source, mask).front();
    };
    CHECK(combine(storedOne, storedOther) == storedOne);
    mask.paint({10, 10}, {150, 90}, 24);
    mask.paint({299, 199}, {299, 199}, 7);

    const StoredPicture combined = combine(storedOne, storedOther);
    Image read(300, 200);
    store.read(combined, store.area(), read);
    CHECK(sameColors(read, paint(300, 200, [&](std::uint32_t x, std::uint32_t y) {
        return colorAt(mask.contains(x, y) ? other : one, x, y);
    })));

    store.read(storedOne, store.area(), read);
    CHECK(sameColors(read, one));
    CHECK(combine(storedOne, storedOne) == storedOne);
}

// As in the editor, whose store knows none of the tiles that the app has stored.
void combinesManyAtOnce() {
    Random random(11);
    PictureStore app(300, 200);
    std::vector<Image> images;
    std::vector<StoredPicture> stored;
    for (int i = 0; i < 120; ++i) {
        images.push_back(i % 3 == 2 ? images.back() : mixedPicture(random, 300, 200));  // some come twice
        stored.push_back(app.add(images.back()));
    }
    std::vector<const StoredPicture*> pictures;
    for (const StoredPicture& each : stored) {
        pictures.push_back(&each);
    }
    PictureStore editor(300, 200);
    Mask mask(300, 200);
    mask.paint({60, 60}, {200, 130}, 90);  // whole tiles inside, parts at the edge
    const auto combined = editor.combine(pictures, stored[5], mask);
    CHECK(combined.size() == stored.size() && combined[5] == stored[5] && combined[1] == combined[2]);
    Image read(300, 200);
    for (std::size_t i = 0; i < combined.size(); i += 7) {
        editor.read(combined[i], editor.area(), read);
        CHECK(sameColors(read, paint(300, 200, [&](std::uint32_t x, std::uint32_t y) {
            return colorAt(mask.contains(x, y) ? images[5] : images[i], x, y);
        })));
    }

    // Two pictures that look alike there, stored apart: nothing is changed, so it is no edit.
    PictureStore other(300, 200);
    const StoredPicture again = other.add(images[5]);
    CHECK(again != stored[5]);
    Mask small(300, 200);
    small.paint({30, 30}, {30, 30}, 20);
    CHECK(editor.combine(std::array{&again}, stored[5], small).front() == again);
}

void refusesAnotherSize() {
    PictureStore store(10, 10);
    CHECK(throws<std::invalid_argument>([&] { (void)store.add(plain(10, 11, 0)); }));
}

}  // namespace

int main() {
    givesBackEveryPicture();
    canStillBeReadWhileItRests();
    holdsLittleWhileItRests();
    keepsTheSameTileOnce();
    sharesTheListsOfTiles();
    keepsATileOnceAlsoIfItIsAllOver();
    packsFlatPicturesSmall();
    staysReadableWhenFull();
    readsAPart();
    combinesWhereTheMaskIsPainted();
    combinesManyAtOnce();
    refusesAnotherSize();
    return checkResult();
}
