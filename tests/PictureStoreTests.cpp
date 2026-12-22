#include "Check.h"
#include "GifSamples.h"
#include "recorder/PictureStore.h"

#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::recorder::Area;
using snip::recorder::BlockSource;
using snip::recorder::HeapBlocks;
using snip::recorder::Mask;
using snip::recorder::PictureStore;
using snip::recorder::StoredPicture;

namespace {

Area whole(const PictureStore& store) {
    return {.left = 0, .top = 0, .right = store.width(), .bottom = store.height()};
}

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
            PictureStore store(width, height, std::make_unique<HeapBlocks>());
            std::vector<Image> images;
            std::vector<StoredPicture> stored;
            for (int i = 0; i < 6; ++i) {
                images.push_back(i % 3 == 2 ? images.front() : mixedPicture(random, width, height));
                stored.push_back(store.add(images.back()));
            }
            Image read(width, height);
            for (std::size_t i = 0; i < images.size(); ++i) {
                store.read(stored[i], whole(store), read);
                CHECK(sameColors(read, images[i]));
                CHECK(read.pixels()[3] == std::byte{0xFF});
            }
            CHECK(stored[2] == stored[0]);
        }
    }
}

void keepsTheSameTileOnce() {
    Random random(6);
    PictureStore store(640, 384, std::make_unique<HeapBlocks>());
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
    for (std::size_t i = 0; i < first.tiles.size(); ++i) {
        changed += first.tiles[i] != second.tiles[i] ? 1U : 0U;
    }
    CHECK(changed == 1);

    CHECK(store.add(one) == first);
    CHECK(store.bytesUsed() == afterOther);
}

void packsFlatPicturesSmall() {
    PictureStore store(1920, 1080, std::make_unique<HeapBlocks>());
    (void)store.add(plain(1920, 1080, 0xF2F2F2));
    CHECK(store.bytesUsed() < 500);
}

class LittleRoom final : public BlockSource {
public:
    std::span<std::byte> newBlock(std::size_t size) override {
        if (std::exchange(used_, true)) {
            throw std::bad_alloc();
        }
        return room_.newBlock(size);
    }

private:
    HeapBlocks room_;
    bool used_ = false;
};

void staysReadableWhenFull() {
    Random random(7);
    PictureStore store(1000, 1000, std::make_unique<LittleRoom>());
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
        store.read(stored[i], whole(store), read);
        CHECK(sameColors(read, images[i]));
    }
}

void readsAPart() {
    Random random(8);
    PictureStore store(300, 200, std::make_unique<HeapBlocks>());
    const Image one = mixedPicture(random, 300, 200);
    const Image other = mixedPicture(random, 300, 200);
    const StoredPicture storedOne = store.add(one);
    const StoredPicture storedOther = store.add(other);
    for (const Area part : {Area{0, 0, 300, 200}, Area{63, 64, 129, 65}, Area{299, 199, 300, 200},
                            Area{70, 70, 80, 90}}) {
        const auto expected = [&](const Image& image) {
            return paint(part.width(), part.height(), [&](std::uint32_t x, std::uint32_t y) {
                return colorAt(image, std::size_t{part.top + y} * 300 + part.left + x);
            });
        };
        Image read(part.width(), part.height());
        store.read(storedOne, part, read);
        CHECK(sameColors(read, expected(one)));
        store.readChanges(&storedOne, storedOther, part, read);
        CHECK(sameColors(read, expected(other)));
        store.readChanges(&storedOther, storedOther, part, read);
        CHECK(sameColors(read, expected(other)));
    }
}

void combinesWhereTheMaskIsPainted() {
    Random random(9);
    PictureStore store(300, 200, std::make_unique<HeapBlocks>());
    const Image one = mixedPicture(random, 300, 200);
    const Image other = mixedPicture(random, 300, 200);
    const StoredPicture storedOne = store.add(one);
    const StoredPicture storedOther = store.add(other);
    Mask mask(300, 200);
    CHECK(store.combine(storedOne, storedOther, mask) == storedOne);
    mask.paint({10, 10}, {150, 90}, 24);
    mask.paint({299, 199}, {299, 199}, 7);

    const StoredPicture combined = store.combine(storedOne, storedOther, mask);
    Image read(300, 200);
    store.read(combined, whole(store), read);
    CHECK(sameColors(read, paint(300, 200, [&](std::uint32_t x, std::uint32_t y) {
        return colorAt(mask.contains(x, y) ? other : one, std::size_t{y} * 300 + x);
    })));

    store.read(storedOne, whole(store), read);
    CHECK(sameColors(read, one));
    CHECK(store.combine(storedOne, storedOne, mask) == storedOne);
}

void refusesAnotherSize() {
    PictureStore store(10, 10, std::make_unique<HeapBlocks>());
    CHECK(throws<std::invalid_argument>([&] { (void)store.add(plain(10, 11, 0)); }));
}

}  // namespace

int main() {
    givesBackEveryPicture();
    keepsTheSameTileOnce();
    packsFlatPicturesSmall();
    staysReadableWhenFull();
    readsAPart();
    combinesWhereTheMaskIsPainted();
    refusesAnotherSize();
    return checkResult();
}
