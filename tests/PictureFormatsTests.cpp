// Packs pictures as each kind of file and reads them again with Windows' own readers, and the GIF also with ours.

#include "Check.h"
#include "GifReader.h"
#include "app/PictureFormats.h"
#include "files/Png.h"
#include "win/Clock.h"
#include "win/Com.h"

#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstddef>
#include <cstdlib>
#include <span>
#include <vector>

using namespace snip;
using namespace snip::app;

namespace {

using Rgb = std::uint32_t;

Image drawn(std::uint32_t width, std::uint32_t height, const auto& pixelAt) {
    Image image(width, height);
    for (std::uint32_t y = 0; y < height; ++y) {
        const auto row = image.row(y);
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::uint32_t pixel = pixelAt(x, y);
            for (unsigned i = 0; i < 4; ++i) {
                row[x * 4 + i] = static_cast<std::byte>(pixel >> (8 * i));
            }
        }
    }
    return image;
}
std::uint32_t pixelOf(const Image& image, std::uint32_t x, std::uint32_t y) {
    std::uint32_t pixel = 0;
    for (unsigned i = 0; i < 4; ++i) {
        pixel |= std::to_integer<std::uint32_t>(image.row(y)[x * 4 + i]) << (8 * i);
    }
    return pixel;
}
int farthest(std::uint32_t a, std::uint32_t b) {
    int most = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        most = std::max(most, std::abs(static_cast<int>((a >> shift) & 0xFF) - static_cast<int>((b >> shift) & 0xFF)));
    }
    return most;
}

// Thin lines in color, as small text is.
std::uint32_t text(std::uint32_t x, std::uint32_t y) {
    return y % 12 < 8 && x % 5 == 1 ? 0xFFC00000 : 0xFFFFFFFF;
}
// A circle that is cut out by hand, with a soft edge.
std::uint32_t freeform(std::uint32_t x, std::uint32_t y) {
    const double distance = std::hypot(static_cast<double>(x) - 40, static_cast<double>(y) - 40);
    const auto alpha = static_cast<std::uint32_t>(std::clamp(35.5 - distance, 0.0, 1.0) * 255);
    return alpha == 0 ? 0 : alpha << 24 | (x < 40 ? 0x000000 : 0x0078D7);
}

void keepsJpgSharp() {
    const Image picture = drawn(200, 120, text);
    const auto bytes = packAs(picture, PictureFormat::Jpg);
    CHECK(bytes.size() > 3 && bytes[0] == std::byte{0xFF} && bytes[1] == std::byte{0xD8});
    const auto back = files::fromPng(bytes);
    CHECK(back && back->width() == 200 && back->height() == 120 && back->isOpaque());
    int worst = 0;
    for (std::uint32_t y = 0; back && y < 120; ++y) {
        for (std::uint32_t x = 0; x < 200; ++x) {
            worst = std::max(worst, farthest(pixelOf(*back, x, y), text(x, y)));
        }
    }
    std::printf("a line one pixel wide in red is off by %d of 255 at most in a JPG\n", worst);
    CHECK(worst < 60);  // with colors at half the size it is about 190
}

void putsFreeformOnWhiteInJpg() {
    const auto back = files::fromPng(packAs(drawn(80, 80, freeform), PictureFormat::Jpg));
    CHECK(back && back->isOpaque() && farthest(pixelOf(*back, 2, 2), 0xFFFFFF) < 4);
    CHECK(back && farthest(pixelOf(*back, 20, 40), 0x000000) < 12 && farthest(pixelOf(*back, 60, 40), 0x0078D7) < 12);
}

void keepsFewColorsInGif() {
    const Image picture = drawn(200, 120, text);
    const auto bytes = packAs(picture, PictureFormat::Gif);
    const test::Gif gif = test::readGif(bytes);
    CHECK(gif.frames.size() == 1 && gif.width == 200 && gif.height == 120);
    CHECK(std::ranges::equal(gif.frames.front().picture.pixels(), picture.pixels()));
    const auto back = files::fromPng(bytes);
    CHECK(back && std::ranges::equal(back->pixels(), picture.pixels()));  // Windows sees the same
}

void keepsTheShapeInGif() {
    const Image picture = drawn(80, 80, freeform);
    const auto bytes = packAs(picture, PictureFormat::Gif);
    const auto back = files::fromPng(bytes);
    const test::Gif gif = test::readGif(bytes);
    CHECK(back && !back->isOpaque());
    bool isRight = back.has_value();
    for (std::uint32_t y = 0; isRight && y < 80; ++y) {
        for (std::uint32_t x = 0; x < 80; ++x) {
            const std::uint32_t is = freeform(x, y);
            const bool isThere = is >> 24 >= 128;
            isRight = isRight && (pixelOf(*back, x, y) >> 24 == 255) == isThere && (pixelOf(gif.frames.front().picture, x, y) >> 24 == 255) == isThere &&
                      (!isThere || ((pixelOf(*back, x, y) ^ is) & 0xFFFFFF) == 0);  // black is there too
        }
    }
    CHECK(isRight);
    // Nothing of it is there at all
    const auto empty = files::fromPng(packAs(Image(3, 2), PictureFormat::Gif));
    CHECK(empty && empty->width() == 3 && pixelOf(*empty, 1, 1) >> 24 == 0);
}

// What a camera writes into the file: where the top and the left of the picture really are.
std::vector<std::byte> withTurn(std::vector<std::byte> jpg, std::uint8_t turn) {
    const std::uint8_t note[] = {0xFF, 0xE1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0,
                                 1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0, turn, 0, 0, 0, 0, 0, 0, 0};
    const auto first = static_cast<std::ptrdiff_t>(4 + (std::to_integer<std::size_t>(jpg[4]) << 8 | std::to_integer<std::size_t>(jpg[5])));
    const auto bytes = std::as_bytes(std::span(note));
    jpg.insert(jpg.begin() + first, bytes.begin(), bytes.end());  // after what each JPG begins with
    return jpg;
}

void standsUpright() {
    constexpr Rgb Red = 0xFF0000;
    constexpr Rgb Green = 0x00FF00;
    constexpr Rgb Blue = 0x0000FF;
    constexpr Rgb White = 0xFFFFFF;
    const auto jpg = packAs(drawn(64, 32, [](std::uint32_t x, std::uint32_t y) { return 0xFF000000 | (y < 16 ? x < 32 ? Red : Green : x < 32 ? Blue : White); }),
                            PictureFormat::Jpg);
    const struct {
        std::uint8_t turn;
        Rgb corners[4];  // at the top left, the top right, the bottom left and the bottom right
    } each[] = {{1, {Red, Green, Blue, White}}, {2, {Green, Red, White, Blue}}, {3, {White, Blue, Green, Red}}, {4, {Blue, White, Red, Green}},
                {5, {Red, Blue, Green, White}}, {6, {Blue, Red, White, Green}}, {7, {White, Green, Blue, Red}}, {8, {Green, White, Red, Blue}},
                {9, {Red, Green, Blue, White}}};
    for (const auto& [turn, corners] : each) {
        const auto back = files::fromPng(withTurn(jpg, turn));
        const bool isOnItsSide = turn >= 5 && turn <= 8;
        const std::uint32_t right = isOnItsSide ? 31 : 63;
        const std::uint32_t bottom = isOnItsSide ? 63 : 31;
        const bool isRight = back && back->width() == right + 1 && back->height() == bottom + 1 && farthest(pixelOf(*back, 0, 0), corners[0]) < 12 &&
                             farthest(pixelOf(*back, right, 0), corners[1]) < 12 && farthest(pixelOf(*back, 0, bottom), corners[2]) < 12 &&
                             farthest(pixelOf(*back, right, bottom), corners[3]) < 12;
        if (!isRight) {
            std::fprintf(stderr, "a photo with the turn %d isn't upright\n", turn);
        }
        CHECK(isRight);
    }
}

std::uint32_t photo(std::uint32_t x, std::uint32_t y) {
    const auto wave = [](double value) { return static_cast<std::uint32_t>(127.5 + 127 * std::sin(value)); };
    return 0xFF000000 | wave(x / 170.0) << 16 | wave(y / 120.0 + x / 400.0) << 8 | wave((x + y) / 260.0);
}

// Many colors and a shape, both at once
void keepsTheShapeOfAPhotoInGif() {
    const auto isThere = [](std::uint32_t x, std::uint32_t y) { return std::hypot(x - 200.0, y - 150.0) < 140; };
    const auto back = files::fromPng(packAs(drawn(400, 300, [&](std::uint32_t x, std::uint32_t y) { return isThere(x, y) ? photo(x * 4, y * 4) : 0; }),
                                            PictureFormat::Gif));
    bool isRight = back.has_value();
    int sums[3]{};
    int count = 0;
    for (std::uint32_t y = 0; isRight && y < 300; ++y) {
        for (std::uint32_t x = 0; x < 400; ++x) {
            const std::uint32_t is = pixelOf(*back, x, y);
            isRight = isRight && (is >> 24 == 255) == isThere(x, y);
            for (int channel = 0; isThere(x, y) && channel < 3; ++channel) {
                sums[channel] += std::abs(static_cast<int>(is >> channel * 8 & 0xFF) - static_cast<int>(photo(x * 4, y * 4) >> channel * 8 & 0xFF));
            }
            count += isThere(x, y);
        }
    }
    CHECK(isRight);
    std::printf("a photo with a shape is off by %.1f, %.1f and %.1f of 255 in a GIF\n", 1.0 * sums[2] / count, 1.0 * sums[1] / count, 1.0 * sums[0] / count);
    CHECK(*std::ranges::max_element(sums) < 16 * count);
}

// As a photo in a snip of the whole screen
void staysCloseWithManyColors() {
    const Image picture = drawn(1920, 1080, photo);
    for (const auto& [format, name] : {std::pair(PictureFormat::Png, "PNG"), std::pair(PictureFormat::Jpg, "JPG"), std::pair(PictureFormat::Gif, "GIF")}) {
        const Time start = now();
        const auto bytes = packAs(picture, format);
        const double took = std::chrono::duration<double, std::milli>(now() - start).count();
        const auto back = files::fromPng(bytes);
        CHECK(back && back->width() == 1920 && back->height() == 1080 && back->isOpaque());
        // Each color of small squares, which is what an eye sees of a pattern
        double off[3]{};  // blue, green, red
        for (std::uint32_t y = 0; back && y < 1080; y += 8) {
            for (std::uint32_t x = 0; x < 1920; x += 8) {
                for (int channel = 0; channel < 3; ++channel) {
                    int sum = 0;
                    for (std::uint32_t i = 0; i < 64; ++i) {
                        const auto part = [channel](std::uint32_t pixel) { return static_cast<int>(pixel >> channel * 8 & 0xFF); };
                        sum += part(pixelOf(*back, x + i % 8, y + i / 8)) - part(photo(x + i % 8, y + i / 8));
                    }
                    off[channel] = std::max(off[channel], std::abs(sum / 64.0));
                }
            }
        }
        std::printf("a full screen with many colors as %s: %zu KB, %.0f ms, off by %.1f, %.1f and %.1f of 255 at most\n", name, bytes.size() / 1024, took, off[2],
                    off[1], off[0]);
        // The 255 colors of a GIF are chosen as the eye sees them, which is worst with blue.
        CHECK(off[2] < 24 && off[1] < 16 && off[0] < 44);
    }
}

}  // namespace

int main() {
    const ComHere com;
    keepsJpgSharp();
    putsFreeformOnWhiteInJpg();
    keepsFewColorsInGif();
    keepsTheShapeInGif();
    keepsTheShapeOfAPhotoInGif();
    staysCloseWithManyColors();
    standsUpright();
    return test::checkResult();
}
