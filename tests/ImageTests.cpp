#include "Check.h"
#include "core/Image.h"

#include <array>
#include <stdexcept>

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

}  // namespace

int main() {
    copiesPaddedRows();
    refusesBadSizes();
    startsEmpty();
    return snip::test::checkResult();
}
