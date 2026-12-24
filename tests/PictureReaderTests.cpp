// Pictures on the graphics chip, made up here, and read back. No screen is read.

#include "Check.h"
#include "GifSamples.h"
#include "capture/ScreenPicture.h"
#include "graphics/Device.h"
#include "recorder/RecordingSession.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::Rect;
using snip::capture::PictureReader;
using snip::capture::ScreenPicture;
using snip::graphics::Device;
using snip::recorder::Patch;
using snip::recorder::TileSet;

namespace {

constexpr std::uint32_t Width = 500;
constexpr std::uint32_t Height = 300;

struct Chip {
    Chip() : picture{.texture = snip::graphics::makeTexture(device, Width, Height, false), .screen = {-500, 0, 0, 300}} {
        device.context->UpdateSubresource(picture.texture.Get(), 0, nullptr, image.pixels().data(), static_cast<UINT>(image.stride()), 0);
    }
    [[nodiscard]] bool isPart(const Rect& area, const std::byte* rows, std::size_t stride) const {
        for (std::int32_t y = area.top; y < area.bottom; ++y, rows += stride) {
            for (std::int32_t x = area.left; x < area.right; ++x) {
                const std::byte* const pixel = rows + static_cast<std::size_t>(x - area.left) * Image::BytesPerPixel;
                const Rgb color = std::to_integer<Rgb>(pixel[2]) << 16 | std::to_integer<Rgb>(pixel[1]) << 8 | std::to_integer<Rgb>(pixel[0]);
                if (color != colorAt(image, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y))) {
                    return false;
                }
            }
        }
        return true;
    }

    Random random{4};
    Image image = paint(Width, Height, [this](auto, auto) { return random.color(); });
    Device device = snip::graphics::createDevice();
    ScreenPicture picture;
};

Rect anywhere(Random& random) {
    const auto left = static_cast<std::int32_t>(random.below(Width));
    const auto top = static_cast<std::int32_t>(random.below(Height));
    return {left, top, left + 1 + static_cast<std::int32_t>(random.below(Width - static_cast<std::uint32_t>(left))),
            top + 1 + static_cast<std::int32_t>(random.below(Height - static_cast<std::uint32_t>(top)))};
}

void readsOneArea() {
    Chip chip;
    PictureReader reader(chip.device);
    for (int i = 0; i < 40; ++i) {  // larger and smaller ones, which take the same room
        const Rect area = anywhere(chip.random);
        const Image image = reader.read(chip.picture, area);
        CHECK(image.width() == static_cast<std::uint32_t>(area.width()) && image.height() == static_cast<std::uint32_t>(area.height()));
        CHECK(image.isOpaque() && chip.isPart(area, image.pixels().data(), image.stride()));
    }
}

void readsSeveralAreas() {
    Chip chip;
    PictureReader reader(chip.device);
    for (int i = 0; i < 40; ++i) {
        std::vector<Rect> areas;
        for (std::uint32_t left = chip.random.below(6); left > 0; --left) {
            areas.push_back(anywhere(chip.random));
        }
        std::vector<Rect> taken;
        reader.read(chip.picture, areas, [&](const Rect& area, const std::byte* rows, std::size_t stride) {
            taken.push_back(area);
            CHECK(chip.isPart(area, rows, stride));
        });
        CHECK(taken == areas);
    }
}

void refusesWhatIsOutside() {
    const Chip chip;
    PictureReader reader(chip.device);
    const auto nothing = [](const Rect&, const std::byte*, std::size_t) { CHECK(false); };
    for (const Rect& wrong : {Rect{0, 0, 501, 10}, Rect{-1, 0, 10, 10}, Rect{10, 10, 10, 20}, Rect{0, 299, 10, 301}}) {
        CHECK(throws<std::invalid_argument>([&] { (void)reader.read(chip.picture, wrong); }));
        const std::vector<Rect> areas{{0, 0, 5, 5}, wrong};
        CHECK(throws<std::invalid_argument>([&] { reader.read(chip.picture, areas, nothing); }));
    }
    const Rect all = chip.picture.whole();
    CHECK(chip.isPart(all, reader.read(chip.picture, all).pixels().data(), std::size_t{Width} * Image::BytesPerPixel));  // and goes on
}

// Whoever takes a picture may fail. The reader must still work after that.
void goesOnAfterAFailure() {
    const Chip chip;
    PictureReader reader(chip.device);
    const std::vector<Rect> areas{chip.picture.whole()};
    CHECK(throws<std::runtime_error>([&] {
        reader.read(chip.picture, areas, [](const Rect&, const std::byte*, std::size_t) { throw std::runtime_error("no memory"); });
    }));
    CHECK(chip.isPart({3, 4, 50, 60}, reader.read(chip.picture, {3, 4, 50, 60}).pixels().data(), std::size_t{47} * Image::BytesPerPixel));
}

// As the recorder does it, for a part of the picture that begins and ends within tiles of it.
void readsTiles() {
    Chip chip;
    PictureReader reader(chip.device);
    const Rect part{37, 11, 451, 283};
    const snip::recorder::TileGrid grid{.width = 414, .height = 272};
    const Image whole = reader.read(chip.picture, part);
    Image shown(grid.width, grid.height);
    Patch patch;
    patch.begin(TileSet::all(grid));
    readTiles(reader, chip.picture, part, patch);
    CHECK(sameColors(patch.toImage(), whole));
    for (int i = 0; i < 40; ++i) {
        TileSet some(grid);
        for (std::uint32_t left = chip.random.below(4); left > 0; --left) {
            const std::uint32_t x = chip.random.below(grid.width);
            const std::uint32_t y = chip.random.below(grid.height);
            some.add({.left = x, .top = y, .right = x + 1 + chip.random.below(150), .bottom = y + 1 + chip.random.below(90)});
        }
        patch.begin(some);
        readTiles(reader, chip.picture, part, patch);
        Patch all = patchOf(plain(grid.width, grid.height, 0));
        patch.addOlder(all);
        const Image mixed = patch.toImage();
        for (std::size_t tile = 0; tile < grid.count(); ++tile) {
            const snip::recorder::Area area = grid.areaOf(tile);
            const Rgb wanted = some.has(tile) ? colorAt(whole, area.right - 1, area.bottom - 1) : 0;
            CHECK(colorAt(mixed, area.right - 1, area.bottom - 1) == wanted);
        }
    }
}

}  // namespace

int main() {
    readsOneArea();
    readsSeveralAreas();
    refusesWhatIsOutside();
    goesOnAfterAFailure();
    readsTiles();
    return checkResult();
}
