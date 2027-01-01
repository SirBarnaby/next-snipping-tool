#include "recorder/video/VideoPicture.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace snip::recorder::video {
namespace {

// What Windows' own encoder can do.
constexpr Extent Largest{.width = 4096, .height = 2304};
constexpr std::uint32_t Smallest = 48;

constexpr Time Longest = std::chrono::seconds(1);

constexpr std::uint32_t even(std::uint32_t size) noexcept { return (size + 1) / 2 * 2; }

// Red, green and blue, in parts of 65,536.
struct Weights {
    std::array<int, 3> light;
    std::array<int, 3> blue;
    std::array<int, 3> red;
};
constexpr int One = 1 << 16;
constexpr Weights Bt601{{16'829, 33'039, 6'416}, {-9'714, -19'071, 28'785}, {28'785, -24'104, -4'681}};
constexpr Weights Bt709{{11'966, 40'254, 4'064}, {-6'596, -22'189, 28'785}, {28'785, -26'145, -2'640}};

struct Color {
    int red = 0;
    int green = 0;
    int blue = 0;

    void add(const Color& other) noexcept {
        red += other.red;
        green += other.green;
        blue += other.blue;
    }
};

Color colorAt(const std::byte* pixel) noexcept {
    return {.red = std::to_integer<int>(pixel[2]), .green = std::to_integer<int>(pixel[1]), .blue = std::to_integer<int>(pixel[0])};
}

// `pixels` are in the color.
std::byte valueOf(const Color& color, const std::array<int, 3>& weights, int start, int pixels) noexcept {
    const int sum = color.red * weights[0] + color.green * weights[1] + color.blue * weights[2];
    return static_cast<std::byte>((start * One * pixels + sum + One * pixels / 2) / (One * pixels));
}

}  // namespace

VideoSize videoSize(Extent clip) noexcept {
    const auto fits = [clip](std::uint32_t times) {
        return clip.width * times <= Largest.width && clip.height * times <= Largest.height;
    };
    Extent picture = clip;
    if (!fits(1)) {
        const double smaller = std::min(static_cast<double>(Largest.width) / clip.width,
                                        static_cast<double>(Largest.height) / clip.height);
        const auto sized = [smaller](std::uint32_t size) {
            return std::max(1U, static_cast<std::uint32_t>(std::lround(size * smaller)));
        };
        picture = {.width = sized(clip.width), .height = sized(clip.height)};
    } else {
        std::uint32_t times = 1;
        while (std::min(clip.width, clip.height) * times < Smallest && fits(times + 1)) {
            ++times;
        }
        picture = {.width = clip.width * times, .height = clip.height * times};
    }
    return {.picture = picture,
            .whole = {.width = std::max(Smallest, even(picture.width)), .height = std::max(Smallest, even(picture.height))}};
}

std::vector<VideoFrame> videoFrames(const Clip& clip) {
    std::vector<VideoFrame> frames;
    Time start{0};
    for (const std::size_t i : clip.playOrder()) {
        for (Time left = clip.frames[i].delay; left > Time{0};) {
            // No tiny rest at the end, which nobody could jump to.
            const Time length = left < 2 * Longest ? left : Longest;
            frames.push_back({.frame = i, .start = start, .length = length});
            start += length;
            left -= length;
        }
    }
    return frames;
}

void toNv12(const Image& picture, Extent whole, std::span<std::byte> to) {
    const Weights& weights = matrixFor(whole) == Matrix::Bt709 ? Bt709 : Bt601;
    const std::size_t lights = std::size_t{whole.width} * whole.height;
    const auto rowAt = [&picture](std::uint32_t y) { return picture.row(std::min(y, picture.height() - 1)).data(); };
    for (std::uint32_t y = 0; y < whole.height; y += 2) {
        const std::array<const std::byte*, 2> rows{rowAt(y), rowAt(y + 1)};
        std::byte* const light = to.data() + std::size_t{y} * whole.width;
        std::byte* const colors = to.data() + lights + std::size_t{y} / 2 * whole.width;
        for (std::uint32_t x = 0; x < whole.width; x += 2) {
            Color square;
            for (std::uint32_t i = 0; i < 4; ++i) {
                const std::uint32_t column = std::min(x + i % 2, picture.width() - 1);
                const Color color = colorAt(rows[i / 2] + std::size_t{column} * 4);
                light[std::size_t{i / 2} * whole.width + x + i % 2] = valueOf(color, weights.light, 16, 1);
                square.add(color);
            }
            colors[x] = valueOf(square, weights.blue, 128, 4);
            colors[x + 1] = valueOf(square, weights.red, 128, 4);
        }
    }
}

}  // namespace snip::recorder::video
