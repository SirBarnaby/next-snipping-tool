#include "app/PictureFormats.h"

#include "files/Jpg.h"
#include "files/Png.h"
#include "recorder/gif/ColorCounter.h"
#include "recorder/gif/ColorTable.h"
#include "recorder/gif/FrameEncoder.h"
#include "recorder/gif/GifFormat.h"
#include "recorder/gif/Picture.h"
#include "recorder/gif/RowProgress.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>

namespace snip::app {

namespace {

// More would take long to choose from, and no table is any better for it.
constexpr std::size_t MostCounted = std::size_t{1} << 18;

// Made of the recorder's own parts, so that it looks like one frame of a recording.
std::vector<std::byte> toGif(const Image& image) {
    using namespace recorder::gif;
    if (image.empty() || image.width() > LongestSide || image.height() > LongestSide) {
        throw std::invalid_argument("A GIF side is 1 to 65535 pixels");
    }
    const recorder::Area whole{.right = image.width(), .bottom = image.height()};
    const auto nothing = std::make_shared<const Picture>(image.width(), image.height());
    const auto wanted = std::make_shared<Picture>(image.width(), image.height());
    wanted->copy(image, whole);
    // A pixel of a GIF is there or it isn't. One that was never drawn can be seen through.
    constexpr std::byte Half{128};
    for (std::uint32_t y = 0; y < image.height(); ++y) {
        const auto pixels = image.row(y);
        const auto colors = wanted->row(y);
        for (std::size_t x = 0; x < colors.size(); ++x) {
            if (pixels[x * Image::BytesPerPixel + 3] < Half) {
                colors[x] = NothingYet;
            }
        }
    }
    ColorCounter colors;
    countNewColors(*nothing, *wanted, whole, colors);
    while (colors.entries().size() > MostCounted) {
        colors.joinRare();
    }
    const ColorTable table = ColorTable::forColors(colors, ColorTable::MostColors, Care::Thorough);
    const auto noFrame = std::make_shared<RowProgress>();
    noFrame->finishRows(image.height());

    Bytes file;
    putStart(file, {.width = image.width(), .height = image.height(), .repeats = 1}, table);
    putDelay(file, {});
    const auto shown = std::make_shared<Picture>(image.width(), image.height());
    const auto progress = std::make_shared<RowProgress>();
    const Bytes frame = std::make_unique<FrameEncoder>()->encode({.before = nothing,
                                                                  .wanted = wanted,
                                                                  .shown = shown,
                                                                  .area = whole,
                                                                  .shared = table,
                                                                  .sharedHasAll = colors.entries().size() <= ColorTable::MostColors,
                                                                  .closeness = {},
                                                                  .previousFrame = noFrame,
                                                                  .progress = progress});
    file.insert(file.end(), frame.begin(), frame.end());
    putEnd(file);
    return file;
}

}  // namespace

std::vector<std::byte> packAs(const Image& picture, PictureFormat format) {
    switch (format) {
        case PictureFormat::Jpg: return files::toJpg(picture);
        case PictureFormat::Gif: return toGif(picture);
        default: return files::toPng(picture);
    }
}

}  // namespace snip::app
