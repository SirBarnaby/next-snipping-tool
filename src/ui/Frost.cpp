#include "ui/Frost.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace snip::ui {

namespace {

using Color = std::array<float, 3>;  // blue, green, red, as the pixels have them

// What is blurred this much needs few points, and each stands for a square of the picture.
struct Coarse {
    int step = 1;
    int width = 0;
    int height = 0;
    std::vector<Color> points;

    [[nodiscard]] Color& at(int x, int y) { return points[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
    [[nodiscard]] const Color& at(int x, int y) const { return const_cast<Coarse*>(this)->at(x, y); }
};

Color averageOf(const Image& picture, int left, int top, int step) {
    std::array<unsigned, 3> sum{};
    for (int y = top; y < top + step; ++y) {
        // Beyond the edge it goes on as at the edge.
        const auto row = picture.row(static_cast<std::uint32_t>(std::clamp(y, 0, static_cast<int>(picture.height()) - 1)));
        for (int x = left; x < left + step; ++x) {
            const auto pixel = static_cast<std::size_t>(std::clamp(x, 0, static_cast<int>(picture.width()) - 1)) * Image::BytesPerPixel;
            for (std::size_t part = 0; part < 3; ++part) {
                sum[part] += std::to_integer<unsigned>(row[pixel + part]);
            }
        }
    }
    const auto count = static_cast<float>(step * step);
    return {static_cast<float>(sum[0]) / count, static_cast<float>(sum[1]) / count, static_cast<float>(sum[2]) / count};
}

// Each point becomes the average of those around it in one direction.
void smooth(Coarse& coarse, int reach, bool isAcross) {
    const int length = isAcross ? coarse.width : coarse.height;
    const int lines = isAcross ? coarse.height : coarse.width;
    std::vector<Color> before(static_cast<std::size_t>(length));
    const auto at = [&](int line, int i) -> Color& { return isAcross ? coarse.at(i, line) : coarse.at(line, i); };
    const auto old = [&](int i) -> const Color& { return before[static_cast<std::size_t>(std::clamp(i, 0, length - 1))]; };
    for (int line = 0; line < lines; ++line) {
        Color sum{};
        for (int i = 0; i < length; ++i) {
            before[static_cast<std::size_t>(i)] = at(line, i);
        }
        for (int i = -reach; i <= reach; ++i) {
            for (std::size_t part = 0; part < 3; ++part) {
                sum[part] += old(i)[part];
            }
        }
        for (int i = 0; i < length; ++i) {
            for (std::size_t part = 0; part < 3; ++part) {
                at(line, i)[part] = sum[part] / static_cast<float>(2 * reach + 1);
                sum[part] += old(i + reach + 1)[part] - old(i - reach)[part];
            }
        }
    }
}

// The same at each start, and without any pattern that an eye could find.
float noiseAt(int x, int y) {
    auto value = static_cast<std::uint32_t>(x) * 0x8DA6B343u ^ static_cast<std::uint32_t>(y) * 0xD8163841u;
    value = (value ^ value >> 13) * 0x5BD1E995u;
    value ^= value >> 15;
    return static_cast<float>(value & 0xFFFF) / 32767.5f - 1.0f;
}

}  // namespace

Image frosted(const Image& picture, const Rect& place, double behind, const Frost& frost) {
    Coarse coarse;
    coarse.step = std::max(1, frost.blur / 6);
    const int margin = 3 * frost.blur / coarse.step + 1;
    coarse.width = place.width() / coarse.step + 2 * margin + 2;
    coarse.height = place.height() / coarse.step + 2 * margin + 2;
    coarse.points.resize(static_cast<std::size_t>(coarse.width) * static_cast<std::size_t>(coarse.height));
    for (int y = 0; y < coarse.height; ++y) {
        for (int x = 0; x < coarse.width; ++x) {
            coarse.at(x, y) = averageOf(picture, place.left + (x - margin) * coarse.step, place.top + (y - margin) * coarse.step, coarse.step);
        }
    }
    // Three averages in a row come very close to a real blur. They reach over whole points, so some
    // of the three take in one more on each side than the others.
    if (const double spread = static_cast<double>(frost.blur) / coarse.step; spread > 0) {
        const int least = std::max(0, (static_cast<int>(std::sqrt(4 * spread * spread + 1)) - 1) / 2);
        const int size = 2 * least + 1;
        const auto narrow = std::lround((12 * spread * spread - 3 * size * size - 12 * size - 9) / (-4.0 * size - 4));
        for (int i = 0; i < 3; ++i) {
            const int reach = i < narrow ? least : least + 1;
            smooth(coarse, reach, true);
            smooth(coarse, reach, false);
        }
    }

    const auto brightness = [](const Color& color) { return 0.11f * color[0] + 0.59f * color[1] + 0.3f * color[2]; };
    const Color tint{static_cast<float>(frost.tint.blue), static_cast<float>(frost.tint.green), static_cast<float>(frost.tint.red)};
    const auto share = static_cast<float>(frost.tintShare);
    const auto dimmed = static_cast<float>(behind);
    Image result(static_cast<std::uint32_t>(place.width()), static_cast<std::uint32_t>(place.height()));
    for (int y = 0; y < place.height(); ++y) {
        const auto row = result.row(static_cast<std::uint32_t>(y));
        // A point lies in the middle of its square.
        const float down = (static_cast<float>(y) + 0.5f) / static_cast<float>(coarse.step) + static_cast<float>(margin) - 0.5f;
        const int above = static_cast<int>(down);
        for (int x = 0; x < place.width(); ++x) {
            const float across = (static_cast<float>(x) + 0.5f) / static_cast<float>(coarse.step) + static_cast<float>(margin) - 0.5f;
            const int before = static_cast<int>(across);
            const float right = across - static_cast<float>(before);
            const float lower = down - static_cast<float>(above);
            Color color{};
            for (std::size_t part = 0; part < 3; ++part) {
                const float upper = std::lerp(coarse.at(before, above)[part], coarse.at(before + 1, above)[part], right);
                const float under = std::lerp(coarse.at(before, above + 1)[part], coarse.at(before + 1, above + 1)[part], right);
                color[part] = std::lerp(upper, under, lower) * dimmed;
            }
            const float bright = brightness(color);
            const float noise = noiseAt(x, y) * static_cast<float>(frost.noise);
            std::uint32_t pixel = 0xFF000000;
            for (std::size_t part = 0; part < 3; ++part) {
                const float value = std::lerp(bright, tint[part], share) + (color[part] - bright) * static_cast<float>(frost.colorShare) + noise;
                pixel |= static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0f, 255.0f))) << 8 * part;
            }
            std::memcpy(row.data() + static_cast<std::size_t>(x) * Image::BytesPerPixel, &pixel, sizeof pixel);
        }
    }
    return result;
}

}  // namespace snip::ui
