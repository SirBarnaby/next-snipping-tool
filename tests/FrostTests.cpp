#include "Check.h"
#include "ui/Frost.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace snip;
using snip::ui::Frost;
using snip::ui::frosted;

namespace {

template <typename ColorOf>
Image paint(int width, int height, ColorOf colorOf) {
    Image image(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::uint32_t color = 0xFF000000 | colorOf(x, y);
            std::memcpy(image.row(static_cast<std::uint32_t>(y)).data() + static_cast<std::size_t>(x) * 4, &color, sizeof color);
        }
    }
    return image;
}

int partOf(const Image& image, int x, int y, int shift) {
    std::uint32_t color = 0;
    std::memcpy(&color, image.row(static_cast<std::uint32_t>(y)).data() + static_cast<std::size_t>(x) * 4, sizeof color);
    return static_cast<int>(color >> shift & 0xFF);
}
bool isNear(int value, double wanted, double by = 1) {
    return std::abs(value - wanted) <= by;
}

void mixesTintAndWhatIsBehind() {
    const Frost frost{.tint = look::rgb(0xE6E6E6), .tintShare = 0.6, .colorShare = 0.5, .noise = 0, .blur = 30};
    const Rect bar{100, 1, 340, 49};
    const Image white = frosted(paint(600, 300, [](int, int) { return 0xFFFFFF; }), bar, 0.4, frost);
    CHECK(white.width() == 240 && white.height() == 48);
    for (const auto& [x, y] : {std::pair{0, 0}, std::pair{239, 47}, std::pair{120, 20}}) {
        CHECK(isNear(partOf(white, x, y, 0), 0.6 * 230 + 0.4 * 102) && partOf(white, x, y, 24) == 0xFF);
    }
    const Image red = frosted(paint(600, 300, [](int, int) { return 0xC80000; }), bar, 0.4, frost);
    const double bright = 0.3 * 80;
    CHECK(isNear(partOf(red, 50, 20, 16), 0.6 * 230 + 0.4 * bright + 0.5 * (80 - bright)));
    CHECK(isNear(partOf(red, 50, 20, 0), 0.6 * 230 + 0.4 * bright - 0.5 * bright));
}

void blursLikeARealOne() {
    // A sharp edge becomes the curve that belongs to this blur.
    const Frost clear{.tint = look::rgb(0), .tintShare = 0, .colorShare = 1, .noise = 0, .blur = 30};
    const Image edge = frosted(paint(1000, 300, [](int x, int) { return x < 500 ? 0u : 0xFFFFFFu; }), {380, 100, 620, 148}, 1, clear);
    double worst = 0;
    for (int x = 0; x < 240; ++x) {
        const double wanted = 127.5 * (1 + std::erf((x + 0.5 - 120) / (30 * std::sqrt(2.0))));
        worst = std::max(worst, std::abs(partOf(edge, x, 24, 0) - wanted));
    }
    std::printf("at most %.1f of 255 from a real blur\n", worst);
    CHECK(worst < 5);
    // Without any blur it is the picture itself, and beyond its edge it goes on.
    const auto sharp = [](int x, int y) { return static_cast<std::uint32_t>(x * 3 % 256 << 16 | y * 5 % 256); };
    const Image same = frosted(paint(64, 40, sharp), {-4, -2, 20, 10}, 1, {.tint = {}, .tintShare = 0, .colorShare = 1, .noise = 0, .blur = 0});
    CHECK(partOf(same, 14, 7, 16) == 30 && partOf(same, 14, 7, 0) == 25 && partOf(same, 0, 0, 16) == 0 && partOf(same, 4 + 8, 0, 0) == 0);
}

void hasQuietNoise() {
    const Frost frost{.tint = look::rgb(0x808080), .tintShare = 1, .colorShare = 0, .noise = 2, .blur = 30};
    const Image flat = frosted(paint(400, 200, [](int, int) { return 0u; }), {0, 0, 240, 48}, 1, frost);
    int least = 255;
    int most = 0;
    double sum = 0;
    for (int y = 0; y < 48; ++y) {
        for (int x = 0; x < 240; ++x) {
            const int value = partOf(flat, x, y, 0);
            least = std::min(least, value);
            most = std::max(most, value);
            sum += value;
            CHECK(value == partOf(flat, x, y, 8) && value == partOf(flat, x, y, 16));  // it has no color
        }
    }
    CHECK(least == 126 && most == 130 && std::abs(sum / (240 * 48) - 128) < 0.2);
}

void saysHowQuickItIs() {
    const Image screen = paint(1920, 1080, [](int x, int y) { return static_cast<std::uint32_t>(x * y); });
    const Frost frost{.tint = look::rgb(0xE6E6E6), .tintShare = 0.6, .colorShare = 0.5, .noise = 2, .blur = 30};
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i) {
        (void)frosted(screen, {840, 1, 1081, 49}, 0.4, frost);
    }
    std::printf("the background of the toolbar takes %.2f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 20);
}

}  // namespace

int main() {
    mixesTintAndWhatIsBehind();
    blursLikeARealOne();
    hasQuietNoise();
    saysHowQuickItIs();
    return test::checkResult();
}
