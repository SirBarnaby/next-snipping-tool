#include "Check.h"
#include "GifSamples.h"
#include "recorder/Pointer.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::recorder::PointerShape;

namespace {

std::vector<std::byte> bytesOf(std::initializer_list<std::uint32_t> argb) {
    std::vector<std::byte> bytes;
    for (const std::uint32_t pixel : argb) {
        for (const unsigned shift : {0U, 8U, 16U, 24U}) {
            bytes.push_back(static_cast<std::byte>(pixel >> shift & 0xFF));
        }
    }
    return bytes;
}

Image drawnOn(Rgb background, const PointerShape& shape) {
    Image image = plain(2, 2, background);
    shape.draw(image, 0, 0);
    return image;
}

void mixesColorWithAlpha() {
    const auto shape =
        PointerShape::fromColor(2, 2, bytesOf({0xFF112233, 0x00FFFFFF, 0x80FF0000, 0x33FFFFFF}), 8);
    const Image image = drawnOn(0x204060, shape);
    CHECK(colorAt(image, 0) == 0x112233);
    CHECK(colorAt(image, 1) == 0x204060);
    CHECK(colorAt(image, 2) == 0x902030);
    CHECK(colorAt(image, 3) == 0x4D6680);
}

void turnsColorsWhereTheMaskSaysSo() {
    const auto shape = PointerShape::fromMaskedColor(
        2, 2, bytesOf({0x00112233, 0xFFFFFFFF, 0xFF000000, 0xFF0F0F0F}), 8);
    const Image image = drawnOn(0x204060, shape);
    CHECK(colorAt(image, 0) == 0x112233);
    CHECK(colorAt(image, 1) == 0xDFBF9F);
    CHECK(colorAt(image, 2) == 0x204060);
    CHECK(colorAt(image, 3) == 0x2F4F6F);
}

// The four things a pixel of a black and white pointer can do: black, white, nothing, turn.
void readsMonochrome() {
    const std::vector bits{std::byte{0b0011'0000}, std::byte{0}, std::byte{0b0101'0000}, std::byte{0}};
    const auto shape = PointerShape::fromMonochrome(4, 1, bits, 2);
    Image image = plain(4, 1, 0x204060);
    shape.draw(image, 0, 0);
    CHECK(colorAt(image, 0) == 0x000000);
    CHECK(colorAt(image, 1) == 0xFFFFFF);
    CHECK(colorAt(image, 2) == 0x204060);
    CHECK(colorAt(image, 3) == 0xDFBF9F);
}

void readsMonochromeWiderThanAByte() {
    // 10 wide and 2 high: covers nothing but the last pixel of each row, first black, then white.
    const std::vector bits{std::byte{0xFF}, std::byte{0b1000'0000}, std::byte{0xFF},
                           std::byte{0b1000'0000}, std::byte{0}, std::byte{0},
                           std::byte{0}, std::byte{0b0100'0000}};
    const auto shape = PointerShape::fromMonochrome(10, 2, bits, 2);
    Image image = plain(10, 2, 0x808080);
    shape.draw(image, 0, 0);
    CHECK(sameColors(image, paint(10, 2, [](std::uint32_t x, std::uint32_t y) -> Rgb {
        return x < 9 ? 0x808080 : y * 0xFFFFFF;
    })));
}

void leavesOutWhatIsOutside() {
    const std::vector<std::byte> solid(std::size_t{4} * 4 * 4, std::byte{0xFF});
    const auto shape = PointerShape::fromColor(4, 4, solid, 16);
    for (const int left : {-100, -4, -3, 0, 5, 7, 8, 2'000'000'000}) {
        for (const int top : {-2'000'000'000, -4, -1, 3, 5, 6, 100}) {
            Image image = plain(8, 6, 0);
            shape.draw(image, left, top);
            CHECK(sameColors(image, paint(8, 6, [&](std::uint32_t x, std::uint32_t y) -> Rgb {
                const std::int64_t shapeX = std::int64_t{x} - left;
                const std::int64_t shapeY = std::int64_t{y} - top;
                const bool inside = shapeX >= 0 && shapeX < 4 && shapeY >= 0 && shapeY < 4;
                return inside ? 0xFFFFFF : 0;
            })));
        }
    }
}

void readsPaddedRows() {
    const auto padded = bytesOf({0xFF000001, 0xDEADBEEF, 0xFF000002});
    const auto shape = PointerShape::fromColor(1, 2, padded, 8);
    Image image = plain(1, 2, 0);
    shape.draw(image, 0, 0);
    CHECK(colorAt(image, 0) == 1);
    CHECK(colorAt(image, 1) == 2);
}

void refusesTooFewBytes() {
    const std::vector<std::byte> bytes(31);
    CHECK(throws<std::invalid_argument>([&] { (void)PointerShape::fromColor(4, 2, bytes, 16); }));
    CHECK(throws<std::invalid_argument>([&] { (void)PointerShape::fromColor(4, 1, bytes, 15); }));
    CHECK(throws<std::invalid_argument>([&] { (void)PointerShape::fromMaskedColor(4, 0, bytes, 16); }));
    CHECK(throws<std::invalid_argument>([&] { (void)PointerShape::fromMonochrome(16, 8, bytes, 2); }));
}

}  // namespace

int main() {
    mixesColorWithAlpha();
    turnsColorsWhereTheMaskSaysSo();
    readsMonochrome();
    readsMonochromeWiderThanAByte();
    leavesOutWhatIsOutside();
    readsPaddedRows();
    refusesTooFewBytes();
    return checkResult();
}
