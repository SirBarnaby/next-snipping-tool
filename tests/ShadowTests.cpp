#include "Check.h"
#include "core/Shadow.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace snip;

namespace {

constexpr ShadowStyle Soft{{{{.blur = 4, .down = 3, .strength = 0.3}, {.blur = 1, .down = 1, .strength = 0.15}}}};

int alphaAt(const Image& image, int x, int y) {
    return std::to_integer<int>(image.row(static_cast<std::uint32_t>(y))[static_cast<std::size_t>(x) * 4 + 3]);
}

Image filled(std::uint32_t width, std::uint32_t height, std::byte alpha) {
    Image image(width, height);
    for (std::size_t i = 3; i < image.pixels().size(); i += 4) {
        image.pixels()[i] = alpha;
    }
    return image;
}

void liesAroundTheThing() {
    constexpr int Margin = Soft.margin();
    const Image shadow = shadowOf(100, 60, Soft);
    CHECK(Margin == 15 && shadow.width() == 130 && shadow.height() == 90);
    // Nothing under the thing itself, and nothing hard at the edge of the picture.
    CHECK(alphaAt(shadow, Margin, Margin) == 0 && alphaAt(shadow, Margin + 99, Margin + 59) == 0 && alphaAt(shadow, 65, 45) == 0);
    for (int x = 0; x < 130; ++x) {
        CHECK(alphaAt(shadow, x, 0) <= 1 && alphaAt(shadow, x, 89) <= 1);
    }
    const int below = alphaAt(shadow, 65, Margin + 60);
    const int above = alphaAt(shadow, 65, Margin - 1);
    const int beside = alphaAt(shadow, Margin - 1, 45);
    CHECK(below > beside && beside > above && above > 0 && below < 0.41 * 255);
    for (int i = 1; i < Margin; ++i) {
        CHECK(alphaAt(shadow, 65, Margin + 60 + i) <= alphaAt(shadow, 65, Margin + 59 + i));  // softer and softer
        CHECK(alphaAt(shadow, Margin - 1 - i, 45) == alphaAt(shadow, 130 - Margin + i, 45));   // the same on both sides
    }
}

void followsAShape() {
    // Something solid has the same shadow either way.
    const Image solid = shadowOf(40, 30, Soft);
    const Image whole = filled(20, 15, std::byte{255});  // half as large, as if it was zoomed
    const Image shaped = shadowOf(40, 30, Soft, &whole);
    for (int y = 0; y < 60; ++y) {
        for (int x = 0; x < 70; ++x) {
            CHECK(std::abs(alphaAt(solid, x, y) - alphaAt(shaped, x, y)) <= 1);
        }
    }
    // Where there is nothing of it, it throws none, and its hole shows what falls into it.
    const Image nothing = filled(40, 30, std::byte{0});
    const Image none = shadowOf(40, 30, Soft, &nothing);
    CHECK(alphaAt(none, 35, 30) == 0 && alphaAt(none, 35, 46) == 0);
    Image ring = filled(40, 30, std::byte{255});
    ring.row(15)[20 * 4 + 3] = std::byte{0};
    CHECK(alphaAt(shadowOf(40, 30, Soft, &ring), 15 + 20, 15 + 15) > 60);
}

void saysHowQuickItIs() {
    const auto took = [](const Image* shape) {
        const auto start = std::chrono::steady_clock::now();
        const Image shadow = shadowOf(1920, 1080, Soft, shape);
        CHECK(!shadow.empty());
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    const Image shape = filled(1920, 1080, std::byte{255});
    const double solid = took(nullptr);
    std::printf("of a whole screen: %.1f ms, with a shape %.1f ms\n", solid, took(&shape));
}

}  // namespace

int main() {
    liesAroundTheThing();
    followsAShape();
    saysHowQuickItIs();
    return test::checkResult();
}
