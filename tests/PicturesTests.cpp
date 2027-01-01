#include "Check.h"
#include "GifSamples.h"
#include "draw/Pictures.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace snip::test;
using namespace snip;
using draw::Area;
using draw::Extent;

namespace {

// Every pixel another one, so that nothing can end up in a wrong place without being seen.
Image numbered(std::uint32_t width, std::uint32_t height) {
    return paint(width, height, [&](std::uint32_t x, std::uint32_t y) { return y * width + x + 1; });
}

std::array<int, 4> pixelAt(const Image& picture, std::uint32_t x, std::uint32_t y) {
    const auto pixel = picture.row(y).subspan(std::size_t{x} * Image::BytesPerPixel, Image::BytesPerPixel);
    return {std::to_integer<int>(pixel[0]), std::to_integer<int>(pixel[1]), std::to_integer<int>(pixel[2]), std::to_integer<int>(pixel[3])};
}

void turns() {
    // Larger than the squares in which it is done, and no multiple of them.
    const Image picture = numbered(71, 45);
    for (int times = 0; times < 4; ++times) {
        const Image turned = draw::turnedPicture(picture, times);
        const Extent size = draw::turnedSize({71, 45}, times);
        CHECK(turned.width() == size.width && turned.height() == size.height);
        bool isRight = true;
        for (std::uint32_t y = 0; y < 45; ++y) {
            for (std::uint32_t x = 0; x < 71; ++x) {
                const Point there{static_cast<int>(x), static_cast<int>(y)};
                const Rect place = draw::turnedPlace({there.x, there.y, there.x + 1, there.y + 1}, {71, 45}, times);
                isRight = isRight && pixelAt(turned, static_cast<std::uint32_t>(place.left), static_cast<std::uint32_t>(place.top)) == pixelAt(picture, x, y);
            }
        }
        CHECK(isRight);
        const Image back = draw::turnedPicture(turned, (4 - times) % 4);
        CHECK(std::ranges::equal(back.pixels(), picture.pixels()));
    }
}

void darkensOnlyAround() {
    const Rgb color = 0x64C8FF;
    Image picture = plain(20, 10, color);
    // Two that share a part, and one that reaches out of the picture.
    const std::vector<Rect> bright{{2, 2, 8, 6}, {5, 4, 12, 8}, {18, -3, 30, 4}};
    draw::dimAround(picture, bright, {0, 0, 20, 10}, 50);
    for (std::uint32_t y = 0; y < 10; ++y) {
        for (std::uint32_t x = 0; x < 20; ++x) {
            const bool isBright = std::ranges::any_of(bright, [&](const Rect& each) { return each.contains({static_cast<int>(x), static_cast<int>(y)}); });
            CHECK(colorAt(picture, x, y) == (isBright ? color : 0x326480U));
        }
    }

    Image part = plain(20, 10, color);
    draw::dimAround(part, {}, {15, 5, 40, 40}, 100);
    CHECK(colorAt(part, 14, 9) == color && colorAt(part, 15, 4) == color && colorAt(part, 15, 5) == 0 && colorAt(part, 19, 9) == 0);
}

void takesAPart() {
    const Image picture = numbered(30, 20);
    const Image part = draw::partOf(picture, {.left = 5, .top = 3, .right = 25, .bottom = 13}, {20, 10}, true);
    CHECK(part.width() == 20 && part.height() == 10);
    CHECK(pixelAt(part, 0, 0) == pixelAt(picture, 5, 3) && pixelAt(part, 19, 9) == pixelAt(picture, 24, 12));

    const Image larger = draw::partOf(plain(30, 20, 0x123456), {.left = 5, .top = 3, .right = 25, .bottom = 13}, {40, 7}, true);
    CHECK(larger.width() == 40 && larger.height() == 7 && larger.isOpaque() && colorAt(larger, 20, 3) == 0x123456);
}

void staysSeeThrough() {
    // The left half white, the right half not there.
    Image picture(40, 10);
    for (std::uint32_t y = 0; y < 10; ++y) {
        std::ranges::fill(picture.row(y).first(20 * Image::BytesPerPixel), std::byte{0xFF});
    }
    const Image half = draw::partOf(picture, {.left = 0, .top = 0, .right = 40, .bottom = 10}, {20, 5}, false);
    CHECK((pixelAt(half, 2, 2) == std::array{255, 255, 255, 255}));
    CHECK((pixelAt(half, 17, 2) == std::array{0, 0, 0, 0}));
    for (std::uint32_t x = 0; x < 20; ++x) {
        const auto pixel = pixelAt(half, x, 2);
        CHECK(pixel[0] <= pixel[3] && pixel[1] <= pixel[3] && pixel[2] <= pixel[3]);
    }
}

void getsABorder() {
    const Image picture = numbered(6, 4);
    const Image framed = draw::withBorder(picture, {.width = 3, .color = 0x00FF8000});
    CHECK(framed.width() == 12 && framed.height() == 10);
    CHECK((pixelAt(framed, 0, 0) == std::array{0x00, 0x80, 0xFF, 0xFF}));
    CHECK(pixelAt(framed, 11, 9) == pixelAt(framed, 0, 0) && pixelAt(framed, 2, 5) == pixelAt(framed, 0, 0));
    CHECK(pixelAt(framed, 3, 3) == pixelAt(picture, 0, 0) && pixelAt(framed, 8, 6) == pixelAt(picture, 5, 3));
    CHECK(std::ranges::equal(draw::withBorder(picture, {}).pixels(), picture.pixels()));
}

}  // namespace

int main() {
    turns();
    darkensOnlyAround();
    takesAPart();
    staysSeeThrough();
    getsABorder();
    return checkResult();
}
