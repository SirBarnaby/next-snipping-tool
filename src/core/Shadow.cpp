#include "core/Shadow.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace snip {

namespace {

using Line = std::vector<float>;

// Three times the mean of what is around each place, which comes close to the bell curve of a real blur.
void blur(Line& line, int radius) {
    const int length = static_cast<int>(line.size());
    const double share = 1.0 / (2 * radius + 1);
    Line next(line.size());
    const auto at = [&](int place) { return place >= 0 && place < length ? line[static_cast<std::size_t>(place)] : 0.0F; };
    for (int pass = 0; pass < 3; ++pass) {
        double sum = 0;
        for (int i = 0; i < radius; ++i) {
            sum += at(i);
        }
        for (int i = 0; i < length; ++i) {
            sum += static_cast<double>(at(i + radius)) - at(i - radius - 1);
            next[static_cast<std::size_t>(i)] = static_cast<float>(sum * share);
        }
        std::swap(line, next);
    }
}

// How dark it is along one side of something solid.
Line across(int length, int before, int whole, int radius) {
    Line line(static_cast<std::size_t>(whole));
    std::fill_n(line.begin() + before, length, 1.0F);
    blur(line, radius);
    return line;
}

// Puts one more layer over what is there already.
void darken(std::byte& alpha, double part) {
    const double before = std::to_integer<int>(alpha) / 255.0;
    alpha = static_cast<std::byte>(static_cast<int>((1 - (1 - before) * (1 - std::clamp(part, 0.0, 1.0))) * 255 + 0.5));
}

void drawSolid(Image& picture, int width, int height, int margin, const ShadowLayer& layer) {
    const int whole = width + 2 * margin;
    const Line columns = across(width, margin, whole, layer.blur);
    const Line rows = across(height, margin + layer.down, height + 2 * margin, layer.blur);
    for (int y = 0; y < height + 2 * margin; ++y) {
        const auto row = picture.row(static_cast<std::uint32_t>(y));
        const bool isBeside = y >= margin && y < margin + height;
        for (int x = 0; x < whole; ++x) {
            if (isBeside && x == margin) {
                x += width;
            }
            darken(row[static_cast<std::size_t>(x) * Image::BytesPerPixel + 3],
                   layer.strength * columns[static_cast<std::size_t>(x)] * rows[static_cast<std::size_t>(y)]);
        }
    }
}

// The same as blur(), for all columns at once. Going along the rows is many times as quick.
void blurColumns(Line& dark, std::size_t wide, int radius) {
    const int high = static_cast<int>(dark.size() / wide);
    const float share = 1.0F / static_cast<float>(2 * radius + 1);
    Line next(dark.size());
    Line sums(wide);
    const auto add = [&](int y, float sign) {
        if (y >= 0 && y < high) {
            const float* const row = dark.data() + static_cast<std::size_t>(y) * wide;
            for (std::size_t x = 0; x < wide; ++x) {
                sums[x] += sign * row[x];
            }
        }
    };
    for (int pass = 0; pass < 3; ++pass) {
        std::ranges::fill(sums, 0.0F);
        for (int y = 0; y < radius; ++y) {
            add(y, 1);
        }
        for (int y = 0; y < high; ++y) {
            add(y + radius, 1);
            add(y - radius - 1, -1);
            float* const row = next.data() + static_cast<std::size_t>(y) * wide;
            for (std::size_t x = 0; x < wide; ++x) {
                row[x] = sums[x] * share;
            }
        }
        std::swap(dark, next);
    }
}

void drawShaped(Image& picture, int width, int height, int margin, const ShadowStyle& style, const Image& shape) {
    const auto wide = static_cast<std::size_t>(width + 2 * margin);
    // Which column of the shape stands at each place
    std::vector<std::size_t> columns(static_cast<std::size_t>(width));
    for (std::size_t x = 0; x < columns.size(); ++x) {
        columns[x] = x * shape.width() / columns.size() * Image::BytesPerPixel + 3;
    }
    const auto rowOf = [&](int y) { return shape.row(static_cast<std::uint32_t>(std::int64_t{y} * shape.height() / height)); };
    Line line(wide);
    for (const ShadowLayer& layer : style.layers) {
        Line dark(wide * static_cast<std::size_t>(height + 2 * margin));
        for (int y = 0; y < height; ++y) {
            std::ranges::fill(line, 0.0F);
            const auto from = rowOf(y);
            for (std::size_t x = 0; x < columns.size(); ++x) {
                line[static_cast<std::size_t>(margin) + x] = static_cast<float>(std::to_integer<int>(from[columns[x]])) / 255.0F;
            }
            blur(line, layer.blur);
            std::ranges::copy(line, dark.begin() + static_cast<std::ptrdiff_t>(wide * static_cast<std::size_t>(margin + layer.down + y)));
        }
        blurColumns(dark, wide, layer.blur);
        for (int y = 0; y < height + 2 * margin; ++y) {
            const auto to = picture.row(static_cast<std::uint32_t>(y));
            const float* const from = dark.data() + static_cast<std::size_t>(y) * wide;
            for (std::size_t x = 0; x < wide; ++x) {
                darken(to[x * Image::BytesPerPixel + 3], layer.strength * from[x]);
            }
        }
    }
    // Less of it where the thing itself lies over it
    for (int y = 0; y < height; ++y) {
        const auto over = rowOf(y);
        const auto to = picture.row(static_cast<std::uint32_t>(margin + y));
        for (std::size_t x = 0; x < columns.size(); ++x) {
            std::byte& alpha = to[(static_cast<std::size_t>(margin) + x) * Image::BytesPerPixel + 3];
            alpha = static_cast<std::byte>(std::to_integer<int>(alpha) * (255 - std::to_integer<int>(over[columns[x]])) / 255);
        }
    }
}

}  // namespace

Image shadowOf(int width, int height, const ShadowStyle& style, const Image* shape) {
    Image picture(static_cast<std::uint32_t>(width + 2 * style.margin()), static_cast<std::uint32_t>(height + 2 * style.margin()));
    if (shape) {
        drawShaped(picture, width, height, style.margin(), style, *shape);
        return picture;
    }
    for (const ShadowLayer& layer : style.layers) {
        drawSolid(picture, width, height, style.margin(), layer);
    }
    return picture;
}

}  // namespace snip
