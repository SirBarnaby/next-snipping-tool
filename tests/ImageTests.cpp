#include "Check.h"
#include "core/Image.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

using snip::Image;
using snip::test::throws;

namespace {

void copiesPaddedRows() {
    // Two rows of one pixel, padded to 8 bytes; the last row has no padding.
    std::array<std::byte, 12> source{};
    source[0] = std::byte{0x11};
    source[4] = std::byte{0xEE};  // padding, must not be copied
    source[8] = std::byte{0x22};

    const Image image = Image::fromRows(1, 2, source, 8);
    CHECK(image.pixels().size() == 8);
    CHECK(image.row(0)[0] == std::byte{0x11});
    CHECK(image.row(1)[0] == std::byte{0x22});
}

void refusesBadSizes() {
    std::array<std::byte, 8> source{};
    CHECK(throws<std::invalid_argument>([] { Image(0, 4); }));
    CHECK(throws<std::invalid_argument>([&] { (void)Image::fromRows(2, 2, source, 8); }));
    CHECK(throws<std::invalid_argument>([&] { (void)Image::fromRows(2, 1, source, 4); }));
    CHECK(throws<std::out_of_range>([] { (void)Image(1, 1).row(1); }));
}

void startsEmpty() {
    const Image image;
    CHECK(image.empty());
    CHECK(image.width() == 0);
}

void movesLeaveNothingBehind() {
    Image first(3, 2);
    Image second(std::move(first));
    CHECK(second.width() == 3 && second.height() == 2 && second.pixels().size() == 24);
    CHECK(first.empty() && first.width() == 0 && first.height() == 0);
    CHECK(throws<std::out_of_range>([&] { (void)first.row(0); }));

    first = std::move(second);
    CHECK(first.width() == 3 && first.pixels().size() == 24);
    CHECK(second.empty() && second.height() == 0);
}

void knowsWhatIsSeeThrough() {
    Image image(2, 1);
    CHECK(!image.isOpaque());
    std::ranges::fill(image.pixels(), std::byte{0xFF});
    CHECK(image.isOpaque());
    image.pixels()[3] = std::byte{0x80};
    image.pixels()[1] = std::byte{0x40};
    const Image shown = multipliedByAlpha(image);
    CHECK(!image.isOpaque() && shown.pixels()[0] == std::byte{0x80} && shown.pixels()[1] == std::byte{0x20});
    CHECK(shown.pixels()[3] == std::byte{0x80} && shown.pixels()[4] == std::byte{0xFF});
    const Image paper = onWhite(image);
    CHECK(paper.isOpaque() && paper.pixels()[0] == std::byte{0xFF} && paper.pixels()[1] == std::byte{0x9F} && paper.pixels()[5] == std::byte{0xFF});
    CHECK(onWhite(Image(1, 1)).pixels()[0] == std::byte{0xFF});
}

void hasAnEdgeOfItsOwn() {
    Image image(3, 3);
    std::ranges::fill(image.pixels(), std::byte{0xFF});
    const Image edged = snip::withEdge(image, 0x6E);
    const auto at = [&edged](std::uint32_t x, std::uint32_t y) { return edged.row(y)[x * Image::BytesPerPixel]; };
    CHECK(at(0, 0) == std::byte{0x6E} && at(2, 0) == std::byte{0x6E} && at(0, 1) == std::byte{0x6E} && at(1, 2) == std::byte{0x6E});
    CHECK(at(1, 1) == std::byte{0xFF} && edged.isOpaque());
    // A freeform snip ends where it was drawn
    image.pixels()[3] = std::byte{0};
    CHECK(snip::withEdge(image, 0x6E).row(0)[0] == std::byte{0xFF});
    CHECK(snip::withEdge({}, 0x6E).empty());
}

}  // namespace

int main() {
    hasAnEdgeOfItsOwn();
    knowsWhatIsSeeThrough();
    copiesPaddedRows();
    refusesBadSizes();
    startsEmpty();
    movesLeaveNothingBehind();
    return snip::test::checkResult();
}
