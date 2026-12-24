#include "Check.h"
#include "core/Blur.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <ranges>
#include <string>

using namespace snip;

namespace {

Image page(std::uint32_t width, std::uint32_t height, const std::function<int(int x, int y)>& shade) {
    Image image(width, height);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const auto pixel = image.row(y).subspan(std::size_t{x} * 4, 4);
            std::ranges::fill(pixel, static_cast<std::byte>(shade(static_cast<int>(x), static_cast<int>(y))));
            pixel[3] = std::byte{0xFF};
        }
    }
    return image;
}

int differenceOf(const Image& a, const Image& b) {
    int most = 0;
    for (std::size_t i = 0; i < a.pixels().size(); ++i) {
        most = std::max(most, std::abs(std::to_integer<int>(a.pixels()[i]) - std::to_integer<int>(b.pixels()[i])));
    }
    return most;
}

// The same surroundings, and something else in the middle.
Image secret(const std::string& words, int surroundings) {
    const auto letters = [words](int x, int y) {
        const std::size_t letter = static_cast<std::size_t>(x / 8);
        return letter < words.size() && (words[letter] >> (y / 3 % 8) & 1) != 0 && x % 8 < 6;
    };
    return page(300, 120, [=](int x, int y) {
        const bool isInside = x >= 40 && x < 240 && y >= 30 && y < 70;
        return isInside ? (letters(x - 40, y - 30) ? 0 : 255) : surroundings + (x * 7 + y * 3) % 40;
    });
}

void hidesForGood() {
    const Blur blur{.area = {40, 30, 240, 70}, .chance = 0x1234567890ull};
    const std::array all{blur.area};
    for (const int surroundings : {0, 100, 200}) {
        const Image first = blurred(secret("Tr0ub4dor&3", surroundings), blur, all);
        const Image second = blurred(secret("", surroundings), blur, all);
        CHECK(first.width() == 200 && first.height() == 40 && std::ranges::equal(first.pixels(), second.pixels()));
        CHECK(first.isOpaque());
        // Its colors are those around it, lighter on dark and darker on light, and never quite plain.
        const auto [least, most] = std::ranges::minmax(std::views::iota(0u, 200u) | std::views::transform([&](unsigned x) {
                                                           return std::to_integer<int>(first.row(20)[std::size_t{x} * 4]);
                                                       }));
        CHECK(least >= surroundings - 30 && most <= surroundings + 40 + 30 && most - least >= 8);
    }
    const Image page = secret("x", 100);
    CHECK(differenceOf(blurred(page, blur, all), blurred(page, {.area = blur.area, .chance = 2}, all)) > 8);  // another pattern

    // What lies under one blur doesn't get into the one beside it either.
    const Rect beside{240, 30, 280, 70};
    const std::array both{blur.area, beside};
    CHECK(std::ranges::equal(blurred(secret("Tr0ub4dor&3", 100), {.area = beside, .chance = 5}, both).pixels(),
                             blurred(secret("", 100), {.area = beside, .chance = 5}, both).pixels()));

    // With nothing around it, it is gray. The transparent part around a freeform snip is nothing too.
    const Rect whole{0, 0, 300, 120};
    const Image gray = blurred(page, {.area = whole, .chance = 5}, std::array{whole});
    CHECK(gray.isOpaque() && std::abs(std::to_integer<int>(gray.row(60)[4 * 150]) - 128) <= 26);
    Image cutOut = secret("x", 200);
    for (std::uint32_t y = 0; y < cutOut.height(); ++y) {
        for (std::size_t x = 0; x < cutOut.stride(); x += 4) {
            cutOut.row(y)[x + 3] = std::byte{0};
        }
    }
    const Image inNothing = blurred(cutOut, blur, all);
    CHECK(inNothing.isOpaque() && std::abs(std::to_integer<int>(inNothing.row(20)[4 * 100]) - 128) <= 26);
    CHECK(blurred(page, {.area = {5, 5, 6, 6}, .chance = 3}, std::array{Rect{5, 5, 6, 6}}).width() == 1);
    CHECK(blurred(page, {.area = {0, 0, 300, 1}, .chance = 3}, std::array{Rect{0, 0, 300, 1}}).height() == 1);
}

}  // namespace

int main() {
    hidesForGood();
    return snip::test::checkResult();
}
